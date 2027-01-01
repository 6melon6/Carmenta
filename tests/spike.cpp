#include "Video.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QElapsedTimer>
#include <QTimer>
#include <QFile>
#include <QDir>
#include <QImage>
#include <QTextStream>
#include <QScreen>
#include <algorithm>

int main(int argc, char** argv) {
    QElapsedTimer t; t.start();
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    QGuiApplication app(argc, argv);
    QFile file("spike.log"); file.open(QFile::WriteOnly);
    QTextStream out(&file);
    qInstallMessageHandler([](QtMsgType,const QMessageLogContext&,const QString& s) {
        QFile f("spike-qt.log"); f.open(QFile::Append); f.write(s.toUtf8()+'\n');
    });
    out<<"app "<<t.elapsed()<<Qt::endl; VideoBridge bridge;Video::bridge=&bridge; auto m = Video::engine = mpv_create();
    for(auto p: {"config=no","load-scripts=no","osc=no","ytdl=no","vo=libmpv","idle=yes","terminal=no",
                 "hwdec=d3d11va-copy","gpu-hwdec-interop=no","vd-lavc-threads=4","volume=0","access-references=no","autoload-files=no",
                 "demuxer=lavf","demuxer-lavf-o=protocol_whitelist=[none]","osd-level=0","input-default-bindings=no"}) {
        auto v=QByteArray(p).split('=');
        if(mpv_set_option_string(m,v[0],p+v[0].size()+1)<0) out<<"unsupported "<<p<<Qt::endl;
    }
    if (mpv_initialize(m)<0) return 2;
    out<<"mpv "<<t.elapsed()<<Qt::endl; int result;
    {
        qmlRegisterType<Video>("Carmenta",1,0,"Video");
        QQmlApplicationEngine engine;
        out<<"qml "<<t.elapsed()<<Qt::endl; engine.loadData(R"(
import QtQuick
import QtQuick.Window
import Carmenta 1.0
Window {
    visible:true; width:960; height:540; color:"black"; title:"Carmenta"
    Video {anchors.fill:parent}
    Rectangle {width:230; anchors.right:parent.right; height:parent.height; color:"#dd17191d"
        ListView { anchors.fill:parent; model:10000; clip:true; reuseItems:true
            delegate:Text {text:"   Carmenta    /    "+(index+1); color:"#98ecd3"; font.pixelSize:16; height:41}
            NumberAnimation on contentY {from:0;to:32000;duration:5400;running:true}
        }
    }
})");
        if (engine.rootObjects().isEmpty()) return 4;
        out<<"window created "<<t.elapsed()<<Qt::endl; auto win = static_cast<QQuickWindow*>(engine.rootObjects().first());
        QList<double> dt; qint64 last=0;
        QObject::connect(win,&QQuickWindow::frameSwapped,win,[&](){
            auto now=t.nsecsElapsed();
            if(!last)out<<"window "<<now/1e6<<Qt::endl;
            if(last && now>800000000 && now<5100000000LL)dt.append((now-last)/1e6);
            last=now;
        },Qt::QueuedConnection);
        auto load=[&](int i) {
            auto p=QDir(app.arguments().at(1)).entryInfoList({"JP-0*.mp4"},QDir::Files,QDir::Name).at(i).absoluteFilePath().toUtf8();
            const char* cmd[]={"loadfile",p.constData(),"replace",nullptr};
            mpv_command_async(m,i+1,cmd);
            out<<"load "<<i<<" "<<t.elapsed()<<Qt::endl;
        };
        QTimer events;
        QObject::connect(&events,&QTimer::timeout,[&]{
            for (;;) {
                auto e=mpv_wait_event(m,0);
                if(e->event_id==MPV_EVENT_NONE)break;
                out<<t.elapsed()<<" "<<mpv_event_name(e->event_id)<<" "<<e->error;
                if (e->event_id==MPV_EVENT_COMMAND_REPLY) {
                    auto n=static_cast<mpv_event_command*>(e->data)->result;
                    out<<" "<<n.format;
                    if(n.format==MPV_FORMAT_NODE_MAP) for (int i=0;i<n.u.list->num;i++)
                        out<<" "<<n.u.list->keys[i]<<"="<<n.u.list->values[i].u.int64;
                }
                if(e->event_id==MPV_EVENT_PLAYBACK_RESTART) {
                    auto s=mpv_get_property_string(m,"hwdec-current"); out<<" hw "<<(s?s:"-");mpv_free(s);
                }
                out<<Qt::endl;
            }
        });
        out<<"start "<<t.elapsed()<<Qt::endl; events.start(25);
        QTimer::singleShot(340,[&]{load(0);});
        QTimer::singleShot(5300,[&]{win->grabWindow().save("spike.png");});
        QTimer::singleShot(2200,[&]{const char* c[]={"seek","12","absolute+exact",nullptr}; mpv_command_async(m,0,c);});
        QTimer::singleShot(3400,[&]{load(1);});
        QTimer::singleShot(5750,[&]{
            std::sort(dt.begin(),dt.end());
            if(dt.size())out<<"frameCount "<<dt.size()<<" p95 "<<dt[int(dt.size()*.95)]<<" p99 "<<dt[int(dt.size()*.99)]<<" max "<<dt.last()<<Qt::endl;
            app.quit();
        });
        result=app.exec();
    }
    mpv_terminate_destroy(m);
    return result;
}


