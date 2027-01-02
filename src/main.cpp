#include "Library.h"
#include "Video.h"
#include "Player.h"
#include "Motion.h"
#include <QAbstractNativeEventFilter>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QScreen>
#include <QFontDatabase>
#include <QSettings>
#include <QStandardPaths>
#include <QDir>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QFile>
#include <QIcon>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QThread>
#include <QMutex>
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <vector>

extern "C" {
    __declspec(dllexport) DWORD NvOptimusEnablement = 1;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

static double stamp() {
    static double freq=[](){ LARGE_INTEGER n;QueryPerformanceFrequency(&n);return double(n.QuadPart); }();
    LARGE_INTEGER n;QueryPerformanceCounter(&n);return n.QuadPart*1000./freq;
}
// In test runs only, emit monotonic times and numeric measurements to an inherited pipe.
static void report(QByteArray message) {
    static QMutex lock;
    QMutexLocker guard(&lock);
    QByteArray bytes=QByteArray::number(stamp(),'f',3)+' '+message+'\n';
    DWORD written=0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),bytes.constData(),DWORD(bytes.size()),&written,nullptr);
}
class Probe : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mode MEMBER mode CONSTANT)
    Q_PROPERTY(QString folder MEMBER folder CONSTANT)
    Q_PROPERTY(int seconds MEMBER seconds CONSTANT)
public:
    QString mode=qEnvironmentVariable("CARMENTA_PROBE"), folder=qEnvironmentVariable("CARMENTA_FIXTURE");
    int seconds=qBound(10,qEnvironmentVariableIntValue("CARMENTA_SECONDS"),7200);
    bool first=true;
    std::atomic_int tag=0;
    std::atomic_bool pending=false;
    double last=0;
    std::vector<double> frames;
    Q_INVOKABLE void mark(QString key,double number=0) {
        if(mode.isEmpty())return;
        report(key.toLatin1()+' '+QByteArray::number(number,'f',2));
    }
    Q_INVOKABLE int item(const QString& prefix) {
        if(!collection || mode.isEmpty())return -1;
        auto* files=collection->files();
        for(int i=0;i<files->rowCount();++i)if(files->index(i,0).data().toString().startsWith(prefix,Qt::CaseInsensitive))return i;
        return -1;
    }
    Library* collection=nullptr;
    QQuickWindow* window=nullptr;
    Q_INVOKABLE void press(int key,int mods=0,bool repeat=false) {
        if(!window||mode.isEmpty())return;
        QKeyEvent down(QEvent::KeyPress,key,Qt::KeyboardModifiers(mods),{},repeat);
        QKeyEvent up(QEvent::KeyRelease,key,Qt::KeyboardModifiers(mods));
        QCoreApplication::sendEvent(window,&down);QCoreApplication::sendEvent(window,&up);
    }
    // Send events only to this application's own scene graph. Coordinates are
    // logical Qt scene coordinates, so this exercises the actual MouseArea.
    Q_INVOKABLE void pointer(int kind, double x, double y) {
        if (!window || mode.isEmpty() || kind<0 || kind>3) return;
        const auto type=kind==0?QEvent::MouseButtonPress:kind==1?QEvent::MouseMove:
                        kind==3?QEvent::MouseButtonDblClick:QEvent::MouseButtonRelease;
        const QPointF pt(x,y);
        QMouseEvent event(type,pt,window->mapToGlobal(pt),kind==1?Qt::NoButton:Qt::LeftButton,
                          kind==2?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
        event.setTimestamp(quint64(stamp()));
        QCoreApplication::sendEvent(window,&event);
    }
    std::atomic<int> stage{0};
    Q_INVOKABLE void afterFrame(int id){stage=id;}
    Q_INVOKABLE void minimizeAndRestore() {
        if (!window || mode!="fullscreen") return;
        window->showMinimized();
        QTimer::singleShot(380,window,[this]{
            mark("wasHidden",window->visibility()==QWindow::Minimized);
            window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized);
        });
    }
    Q_INVOKABLE void sample(bool active) { tag=active?1:0; }
    void onSwap(){
        if(first){first=false;report("window");}
        if(auto id=stage.exchange(0))report("present "+QByteArray::number(id));
        if(pending.exchange(false))report("swap");
        auto now=stamp();
        if(tag) {
            if(last>0 && now-last>50.0)report("longFrame "+QByteArray::number(now-last,'f',2));
            if(last>0 && frames.size()<1000000)frames.push_back(now-last);
            last=now;
        } else last=0;
    }
    void summary(){
        if(frames.empty())return;
        std::sort(frames.begin(),frames.end());
        auto pc=[this](double f){return QByteArray::number(frames[size_t((frames.size()-1)*f)],'f',3);};
        report("frames "+QByteArray::number(qulonglong(frames.size()))+" "+pc(.5)+" "+pc(.95)+" "+pc(.99)+" "+pc(1)
               +" "+QByteArray::number(qlonglong(frames.end()-std::upper_bound(frames.begin(),frames.end(),50.))));
    }
};

struct Events : QAbstractNativeEventFilter {
    Player* player=nullptr;
    HWND hwnd=nullptr;
    QSize masked;
    bool nativeEventFilter(const QByteArray&,void* message,qintptr*) override {
        auto *msg=static_cast<MSG*>(message);
        if (msg->message==WM_SETTINGCHANGE)player->systemMotion();
        if (!hwnd || msg->hwnd!=hwnd) return false;
        // On some Windows OpenGL drivers an exact monitor-sized borderless
        // surface stops presenting or retains the previous window-sized frame.
        // Keep it composited with a single extra physical row below the screen.
        if (msg->message==WM_WINDOWPOSCHANGING && !(GetWindowLongPtrW(hwnd,GWL_STYLE)&WS_CAPTION)) {
            auto *pos=reinterpret_cast<WINDOWPOS*>(msg->lParam);
            RECT dest{};
            if (pos->flags&SWP_NOSIZE) return false;
            if (pos->flags&SWP_NOMOVE) {
                if (!GetWindowRect(hwnd,&dest))return false;
            } else {
                dest.left=pos->x; dest.top=pos->y;
            }
            dest.right=dest.left+pos->cx; dest.bottom=dest.top+pos->cy;
            MONITORINFO screen{sizeof(screen)};
            if (GetMonitorInfoW(MonitorFromRect(&dest,MONITOR_DEFAULTTONEAREST),&screen)
                && EqualRect(&dest,&screen.rcMonitor)) ++pos->cy;
        }
        // Clip the extra row if another monitor begins immediately below.
        // Only manage a region on our own HWND and undo it on restoration.
        if (msg->message==WM_WINDOWPOSCHANGED && (!masked.isEmpty() || GetSystemMetrics(SM_CMONITORS)>1)) {
            RECT rect{};
            MONITORINFO screen{sizeof(screen)};
            QSize clip;
            if (!(GetWindowLongPtrW(hwnd,GWL_STYLE)&WS_CAPTION) && GetWindowRect(hwnd,&rect)
                && GetMonitorInfoW(MonitorFromRect(&rect,MONITOR_DEFAULTTONEAREST),&screen)) {
                RECT row{rect.left,rect.bottom-1,rect.right,rect.bottom};
                --rect.bottom;
                if (EqualRect(&rect,&screen.rcMonitor) && MonitorFromRect(&row,MONITOR_DEFAULTTONULL))
                    clip=QSize(rect.right-rect.left,rect.bottom-rect.top);
            }
            if (clip!=masked) {
                auto region=clip.isEmpty()?nullptr:CreateRectRgn(0,0,clip.width(),clip.height());
                const QSize previous=masked;
                masked=clip; // SetWindowRgn may synchronously deliver messages.
                if ((!clip.isEmpty() && !region) || !SetWindowRgn(hwnd,region,TRUE)) {
                    if(region)DeleteObject(region);
                    masked=previous;
                }
            }
        }
        return false;
    }
};

int main(int argc,char** argv) {
    qputenv("QML_DISABLE_DISK_CACHE","1");
    qputenv("QT_QUICK_CONTROLS_STYLE","Basic");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    QGuiApplication app(argc,argv);
    app.setApplicationName("Carmenta");
    app.setOrganizationName("Carmenta");
    // A new supplementary-plane character during a fling must not force a
    // synchronous lookup through every installed font on the machine.
    QFontDatabase::setApplicationFallbackFontFamilies(QChar::Script_Common,
        {"Segoe UI Emoji","Segoe UI Symbol","Microsoft YaHei UI"});
    QFont font("Microsoft YaHei UI");
    font.setPixelSize(14);app.setFont(font);
    // Only a dedicated test run may automate edits. Give it two disposable
    // copies so it cannot rename anything in the supplied fixture directory.
    std::unique_ptr<QTemporaryDir> renameFixture;
    Probe probe;
    if(probe.mode=="rename"){
        if(!app.arguments().contains("--test-rename"))return 4;
        const QString seed=Library::localFile(probe.folder+"/Example.MOV");
        if(seed.isEmpty() || QFileInfo(seed).size()>16*1024*1024)return 4;
        renameFixture=std::make_unique<QTemporaryDir>();
        if(!renameFixture->isValid())return 4;
        probe.folder=renameFixture->path();
        for(const auto *name:{"/Example.MOV","/Taken.MOV"})
            if(!QFile::copy(seed,probe.folder+name))return 4;
    }
    bool test=!probe.mode.isEmpty();
    if(test){
        report("init");
        qInstallMessageHandler([](QtMsgType,const QMessageLogContext&,const QString& s){
            if(s.contains("qrc:")||s.startsWith("QQml")||s.contains("QML"))report("qml "+s.toUtf8().replace('\n',' '));
        });
    }
    QSettings prefs(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/options.ini",QSettings::IniFormat);
    qmlRegisterType<Video>("Carmenta",1,0,"VideoSurface");
    qmlRegisterType<Spring>("Carmenta",1,0,"Spring");
    qmlRegisterType<Glyph>("Carmenta",1,0,"Glyph");
    VideoBridge bridge;Video::bridge=&bridge;
    Player player;

    Events events;events.player=&player; app.installNativeEventFilter(&events);
    player.setVolume(test?2:prefs.value("volume",60).toInt());
    player.setMuted(test||prefs.value("muted",false).toBool());
    player.setReduced(!test&&prefs.value("reduced",false).toBool());
    player.setFill(!test&&prefs.value("fill",false).toBool());
    player.setHardware(test?probe.mode!="software":prefs.value("hardware",true).toBool());
    Library lib;probe.collection=&lib;
    QObject::connect(&lib,&Library::play,&player,&Player::play);
    QObject::connect(&player,&Player::renamed,&lib,&Library::renamed);
    QObject::connect(&player,&Player::stopped,&lib,&Library::stopSelection);
    QObject::connect(&lib,&Library::subtitle,&player,&Player::addSubtitle);
    QObject::connect(&player,&Player::finished,&lib,[&]{
        if(lib.loop()==2&&lib.current()>=0) player.retry();
        else if(lib.hasStep(1))lib.step(1);
    });
    int rc;
    {
        QQmlApplicationEngine engine;
        lib.install(&engine);
        engine.rootContext()->setContextProperty("player",&player);
        engine.rootContext()->setContextProperty("library",&lib);
        engine.rootContext()->setContextProperty("probe",&probe);
        engine.load(QUrl("qrc:/qml/Main.qml"));
        if(engine.rootObjects().isEmpty())return 3;
        auto* w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        auto* video=w->findChild<Video*>("video");
        if (!video)return 4;
        // Keep the libmpv render context attached to this window across
        // minimize/fullscreen transitions, even with playback paused.
        w->setPersistentGraphics(true);
        w->setPersistentSceneGraph(true);
        player.attach(video);
        w->setProperty("queueGrid",!test && prefs.value("queueGrid",false).toBool());
        w->setProperty("clarity",test?65:qBound(1,prefs.value("clarity",65).toInt(),100));
        w->setProperty("enhanced",!test && prefs.value("enhanced",false).toBool());
        w->setProperty("animationModel",!test && prefs.value("animationModel",false).toBool());
        w->setProperty("aiRequested",!test && prefs.value("aiRequested",false).toBool());
        auto usable=w->screen()->availableGeometry();
        int width=test?1060:prefs.value("width",1120).toInt();
        int height=test?620:prefs.value("height",660).toInt();
        w->resize(qBound(640,width,qMax(640,usable.width()-32)),qBound(400,height,qMax(400,usable.height()-56)));
        w->setPosition(usable.center()-QPoint(w->width()/2,w->height()/2-10));
        // Closing a maximized/fullscreen window changes visibility to Hidden
        // before exec() returns. Only remember sizes from normal window mode.
        QSize normalSize=w->size();
        auto rememberSize=[w,&normalSize] {
            if(w->visibility()==QWindow::Windowed)normalSize=w->size();
        };
        QObject::connect(w,&QWindow::widthChanged,w,rememberSize,Qt::QueuedConnection);
        QObject::connect(w,&QWindow::heightChanged,w,rememberSize,Qt::QueuedConnection);
        BOOL dark=TRUE;auto h=reinterpret_cast<HWND>(w->winId());
        events.hwnd=h;
        DwmSetWindowAttribute(h,20,&dark,sizeof(dark));
        COLORREF col=RGB(16,18,22);DwmSetWindowAttribute(h,35,&col,sizeof(col));
        if(test){
            probe.window=w;
            QObject::connect(&bridge,&VideoBridge::aiState,&probe,[&](int state,quint64){probe.mark("ai-state",state);});
            QObject::connect(&bridge,&VideoBridge::reusePrediction,&probe,[&]{probe.mark("ai-reuse",1);});
            QObject::connect(&bridge,&VideoBridge::inference,&probe,[&](double ms){probe.mark("ai-ms",ms);});
            if(probe.mode=="background"){
                // A native timer keeps the scenario advancing when Qt Quick is suspended.
                QTimer::singleShot(4000,w,[w]{w->showMinimized();});
                QTimer::singleShot(5100,w,[&]{
                    probe.mark("hidden",!w->isExposed());lib.step(1);
                });
                QTimer::singleShot(19000,w,[&]{
                    probe.mark("backgroundRow",lib.current());
                    probe.mark("backgroundPosition",player.position());
                    w->showNormal();
                });
                QTimer::singleShot(21200,w,[&]{
                    probe.mark("restored",player.visibleFrame() && lib.current()==1);
                    probe.mark("done");app.quit();
                });
            }
            QObject::connect(w,&QQuickWindow::frameSwapped,&probe,&Probe::onSwap,Qt::DirectConnection);
            QObject::connect(&player,&Player::measure,&probe,[&](QByteArray key,double n){probe.mark(key,n);});
            QObject::connect(&player,&Player::activating,&probe,[&]{probe.mark("activate",lib.current());});
            QObject::connect(&player,&Player::decoding,&probe,[&]{probe.mark("decoded",lib.current());});
            QObject::connect(&player,&Player::firstFrame,&probe,[&]{
                probe.pending=true;
                probe.mark("texture",lib.current());probe.mark("hwcopy",player.decoder().contains("d3d11va"));
            });
            QObject::connect(&player,&Player::status,&probe,[&]{
                if(player.phase()==PlaybackState::Failed)probe.mark("error",lib.current());
            });
            QTimer::singleShot(1000*(probe.seconds+30),&app,&QCoreApplication::quit);
        }
        w->show();
        rc=app.exec();
        // Detach callbacks and stop playback before the scene graph is torn down.
        player.shutdown();
        if(test)report("stopped");
        if(!test){
            prefs.setValue("width",normalSize.width());prefs.setValue("height",normalSize.height());
            prefs.setValue("queueGrid",w->property("queueGrid"));
            prefs.setValue("enhanced",w->property("enhanced"));
            prefs.setValue("clarity",w->property("clarity"));
            prefs.setValue("animationModel",w->property("animationModel"));
            prefs.setValue("aiRequested",w->property("aiRequested"));
            prefs.setValue("fill",player.fill());
            prefs.setValue("volume",player.volume());prefs.setValue("muted",player.muted());
            prefs.setValue("hardware",player.hardware());prefs.setValue("reduced",player.reduced());
        }
    }
    if(test){report("unloaded");probe.summary();}
    app.removeNativeEventFilter(&events);
    return rc;
}
#include "main.moc"
