#include "Player.h"
#include "Library.h"
#include "Video.h"
#include <QFile>
#include <QThread>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QStringDecoder>
#include <QDir>
#include <QRegularExpression>
#include <cmath>
#include <windows.h>

namespace {
const mpv_node* field(const mpv_node& n,const char* key) {
    if (n.format==MPV_FORMAT_NODE_MAP)
        for(int i=0;i<n.u.list->num;i++)
            if (!strcmp(n.u.list->keys[i],key)) return &n.u.list->values[i];
    return nullptr;
}
QString text(const mpv_node& n,const char* key) {
    auto p=field(n,key);
    return p && p->format==MPV_FORMAT_STRING?QString::fromUtf8(p->u.string):QString();
}
QByteArray subtitleBytes(const QString& file) {
    auto valid=Library::localFile(file,true);
    if(valid.isEmpty())return {};
    QFile f(Library::nativePath(valid));
    if(!f.open(QFile::ReadOnly) || f.size()>12*1024*1024)return {};
    QByteArray raw=f.readAll();
    if(raw.size()<2)return {};
    if (raw.startsWith("\xff\xfe") || raw.startsWith("\xfe\xff") || !raw[0] || !raw[1]){
        QStringDecoder decode(!raw[0]?QStringDecoder::Utf16BE:QStringDecoder::Utf16);
        QString s=decode(raw);return s.toUtf8();
    }
    if (raw.isValidUtf8())return raw;
    int n=MultiByteToWideChar(54936,MB_ERR_INVALID_CHARS,raw.constData(),int(raw.size()),nullptr,0);
    if (n<=0)return {};
    QString wide(n,Qt::Uninitialized);
    MultiByteToWideChar(54936,MB_ERR_INVALID_CHARS,raw.constData(),int(raw.size()),reinterpret_cast<wchar_t*>(wide.data()),n);
    return wide.toUtf8();
}
}
Player::Player(QObject* parent): QObject(parent) {
    instrument=!qEnvironmentVariableIsEmpty("CARMENTA_PROBE");
    systemMotion();
    io.setMaxThreadCount(2);
    for (auto t:{&positionGate,&scrubTimeout,&watchdog}) t->setSingleShot(true);
    connect(&positionGate,&QTimer::timeout,this,&Player::progress);
    connect(&scrubTimeout,&QTimer::timeout,this,[this]{finishScrubSeek(false);});
    connect(&watchdog,&QTimer::timeout,this,[this]{
        if(state.phase!=PlaybackState::Opening)return;
        // A hidden scene graph may skip swaps while audio and decoding continue.
        // Never treat that as a decoder timeout. Recheck when the window is back.
        if(view && view->window() && !view->window()->isExposed() && (backgroundStart || !graphicsReady)){
            watchdog.start(12000);return;
        }
        fail("打开超时，请检查文件或磁盘",true);
    });
}

static std::shared_ptr<mpv_handle> createEngine(bool instrument) {
    std::shared_ptr<mpv_handle> core(mpv_create(),[](mpv_handle* m){if(m)mpv_terminate_destroy(m);});
    auto m=core.get();
    if(!m)return {};
    // No shell, log file, on-disk cache, secondary sources, playlists or user scripting.
    for(auto p: {"config=no","terminal=no","load-scripts=no","osc=no","ytdl=no","scripts=",
                 "vo=libmpv","idle=yes","hwdec=d3d11va-copy","gpu-hwdec-interop=no","keepaspect=yes",
                 "access-references=no","autoload-files=no","demuxer=lavf",
                 "demuxer-lavf-o=protocol_whitelist=[none]","osd-level=0","input-default-bindings=no",
                 "input-vo-keyboard=no","input-ipc-server=","input-media-keys=no","load-unsafe-playlists=no",
                 "sub-auto=no","audio-file-auto=no","cover-art-auto=no","audio-display=no","input-terminal=no","vd-lavc-o=max_pixels=35500000","resume-playback=no","save-position-on-quit=no",
                 "watch-later-options=","gpu-shader-cache=no","cache=no","demuxer-max-bytes=24MiB",
                 "demuxer-max-back-bytes=8MiB","audio-pitch-correction=yes","tone-mapping=bt.2446a",
                 "target-prim=bt.709","target-trc=bt.1886","target-peak=203","hdr-compute-peak=no","dscale=bilinear","cscale=bilinear",
                 "vd-lavc-threads=3","hwdec-extra-frames=2","sub-codepage=utf-8","keep-open=no","video-sync=audio",
                 "volume=60","audio-buffer=0.12","video-output-levels=full"}) {
        auto key=QByteArray(p).split('=').first();
        if (mpv_set_option_string(m,key,p+key.size()+1)<0) {
            return {};
        }
    }
    if(instrument && qEnvironmentVariable("CARMENTA_PROBE")=="noaudio")mpv_set_option_string(m,"audio","no");
    if(mpv_initialize(m)<0){return {};}
    return core;
}

// A cold launch creates only the empty Quick scene. Start the playback engine
// on a worker when the browser opens. Early activation keeps the latest serial.
void Player::prepare() {
    if(preparing||m||closing)return;
    preparing=true;
    const QFont uiFont=QGuiApplication::font();
    io.start([uiFont]{
        // Materialize the system fallback set once on a worker before any fling.
        (void) QFontMetrics(uiFont).horizontalAdvance(QString::fromUcs4(U"\U0001F642"));
    });
    io.start([this]{
        auto result=createEngine(instrument);
        QMetaObject::invokeMethod(this,[this,result=std::move(result)]{
            preparing=false;
            if(closing)return;
            core=result;m=core.get();
            if(!m){fail("无法初始化播放引擎，请检查便携包",false);return;}
            bindEngine();
            emit activated();
            if(view)view->update();
        },Qt::QueuedConnection);
    });
}

void Player::bindEngine() {
    Video::engine=m;
    set("volume",QByteArray::number(level));
    set("mute",mute?"yes":"no");
    set("speed",QByteArray::number(rate));
    set("panscan",crop?"1":"0");
    mpv_observe_property(m,1,"time-pos",MPV_FORMAT_DOUBLE);
    mpv_observe_property(m,2,"duration",MPV_FORMAT_DOUBLE);
    mpv_observe_property(m,3,"track-list",MPV_FORMAT_NODE);
    mpv_observe_property(m,4,"hwdec-current",MPV_FORMAT_STRING);
    mpv_observe_property(m,13,"video-out-params",MPV_FORMAT_NODE);
    mpv_observe_property(m,14,"container-fps",MPV_FORMAT_DOUBLE);
    if(instrument) {
        mpv_observe_property(m,5,"pause",MPV_FORMAT_FLAG);
        mpv_observe_property(m,6,"frame-drop-count",MPV_FORMAT_INT64);
        mpv_observe_property(m,7,"decoder-frame-drop-count",MPV_FORMAT_INT64);
        mpv_observe_property(m,8,"avsync",MPV_FORMAT_DOUBLE);
        mpv_observe_property(m,9,"video-out-params/w",MPV_FORMAT_INT64);
        mpv_observe_property(m,10,"video-out-params/h",MPV_FORMAT_INT64);
        mpv_observe_property(m,11,"audio-params/samplerate",MPV_FORMAT_INT64);
        mpv_observe_property(m,12,"sub-text",MPV_FORMAT_STRING);
    }
    mpv_set_wakeup_callback(m,[](void* p){
        auto self=static_cast<Player*>(p);
        if(!self->pending.exchange(true))
            QMetaObject::invokeMethod(self,[self]{self->pending=false;self->dispatch();},Qt::QueuedConnection);
    },this);
}
void Player::shutdown() {
    closing=true;
    resetScrub();
    if(!m)return;
    state.stop();
    mpv_set_wakeup_callback(m,nullptr,nullptr);
    const char* c[]={"stop",nullptr};
    mpv_command_async(m,0,c);
}
Player::~Player() {
    renameIO.waitForDone();
    io.clear();io.waitForDone();
    if(m) {
        mpv_set_wakeup_callback(m,nullptr,nullptr);
        core.reset();m=nullptr;
    }
}
void Player::attach(Video* v) {
    view=v;
    connect(v,&Video::glReady,this,[this]{
        graphicsReady=true;
        if(state.phase==PlaybackState::Opening&&state.wanted<0)submit();
    });
    connect(v,&Video::rendered,this,[this](quint64 g){
        if (!state.ready(g)||shown)return;
        watchdog.stop();shown=true;
        state.phase=paused?PlaybackState::Paused:PlaybackState::Playing;
        emit status();emit firstFrame();
    });
    connect(v,&Video::glError,this,[this]{
        fail("无法初始化 OpenGL，请检查显卡驱动",false);
    });
    connect(v,&Video::renderError,this,[this](quint64 request){
        if(request==state.generation && state.active())fail("画面渲染失败，请重试或检查显卡驱动",true);
    });
}
void Player::systemMotion() {
    BOOL enabled=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0);
    noMotion=!enabled;emit settings();
}
void Player::set(const char* key,QByteArray value) {
    if(!m)return;
    char* data=value.data();
    mpv_set_property_async(m,0,key,MPV_FORMAT_STRING,&data);
}
void Player::setHardware(bool v) {
    if(preferHw==v)return;
    preferHw=v; emit status();
    if(hasMedia())emit notice("解码偏好将在下次打开视频时生效");
}
void Player::setReduced(bool v) { reduce=v;emit settings(); }
void Player::setFill(bool value) {
    if(crop==value)return;
    crop=value;
    if(view){view->crop=value;view->update();}
    set("panscan",crop?"1":"0");
    emit settings();
}
void Player::setVolume(int v) {
    level=qBound(0,v,100);set("volume",QByteArray::number(level));
    if(mute&&level>0)setMuted(false);
    emit settings();
}
void Player::setMuted(bool v) { mute=v;set("mute",v?"yes":"no");emit settings(); }
void Player::setSpeed(double v) {
    rate=qBound(.25,v,4.);
    if(view){view->rate=rate;view->update();}
    set("speed",QByteArray::number(rate));emit settings();
}
void Player::stop() {
    state.stop();watchdog.stop();resetScrub();
    const char* c[]={"stop",nullptr};if(m)mpv_command_async(m,0,c);
    path.clear();error.clear();shown=false;pos=length=0;streams.clear();
    emit stopped();
    emit tracksChanged();emit progress();emit status();
}
void Player::retry(){if(hasMedia())issue(!preferHw);}
void Player::play(QString file) {path=std::move(file);issue(!preferHw);}
void Player::renameVideo(const QString& stem) {
    if(renameInProgress)return;
    if(closing || !shown || !state.ready(state.generation) || fileIdentity.isEmpty()) {
        emit renameResult("无法确认文件，请重新打开视频");
        return;
    }
    const auto old=path;
    const auto identity=fileIdentity;
    renameInProgress=true;
    emit renameBusyChanged();
    // A switch clears the read queue. An already confirmed rename must not
    // be cancelled with those reads, or be applied to the next video.
    renameIO.start([this,old,identity,stem]{
        QString target;
        bool sharing=false;
        auto problem=Library::renameLocal(old,stem,target,sharing,identity);
        // A thumbnail reader can hold a short-lived sharing lock.
        if(sharing) {
            QThread::msleep(75);
            problem=Library::renameLocal(old,stem,target,sharing,identity);
        }
        QMetaObject::invokeMethod(this,[this,old,identity,target,problem]{
            renameInProgress=false;
            if(closing)return;
            if(problem.isEmpty() && target!=old) {
                if(path==old && fileIdentity==identity)path=target;
                emit renamed(old,target);
                emit status();
            }
            emit renameBusyChanged();
            emit renameResult(problem);
        },Qt::QueuedConnection);
    });
}
void Player::issue(bool software) {
    fileIdentity.clear();
    backgroundStart=false;
    if(view){view->setSourceSize({});view->displaySize={};view->fps=30;view->crop=crop;view->rate=rate;}
    state.begin(software);
    resetScrub();
    emit activating();
    shown=false;paused=false;error.clear();hw.clear();pos=length=0;
    streams.clear();emit tracksChanged();emit progress();emit status();
    watchdog.start(12000);
    if(!m){prepare();return;}
    if(graphicsReady)submit();
}
void Player::submit() {
    const auto gen=state.generation;
    io.clear();
    // Validation is separate from scanning and thumbnail work. Invalidate old sound immediately.
    set("pause","yes");
    io.start([this,file=path,gen]{
        QString valid=Library::localFile(file);
        // Large MP4/MKV indices and slow disks can need longer to open or seek.
        // Change the deadline, never the packet budget. No whole-file reads.
        const bool large=!valid.isEmpty() && QFileInfo(Library::nativePath(valid)).size()>=(1LL<<30);
        const auto identity=valid.isEmpty()?QByteArray():Library::localIdentity(valid);
        QMetaObject::invokeMethod(this,[this,valid,gen,large,identity]{
            if(gen!=state.generation||state.phase!=PlaybackState::Opening)return;
            if(valid.isEmpty()){fail("无法读取文件，可能已被移动或删除",false);return;}
            fileIdentity=identity;
            largeMedia=large;
            if(largeMedia)watchdog.start(30000);
            if(instrument)emit measure("large-policy",largeMedia);
            set("hwdec",state.software?"no":"d3d11va-copy");
            auto utf8=Library::nativePath(valid).toUtf8();
            const char* cmd[]={"loadfile",utf8.constData(),"replace",nullptr};
            if(mpv_command_async(m,gen,cmd)<0){fail("无法提交播放请求",false);return;}
            set("pause","no");
        },Qt::QueuedConnection);
    },1);
}
void Player::fail(QString message,bool fallback) {
    if(fallback && !state.software){issue(true);return;}
    watchdog.stop();resetScrub();shown=false;
    state.phase=PlaybackState::Failed;state.wanted=-1;
    const char* cmd[]={"stop",nullptr};if(m)mpv_command_async(m,0,cmd);
    error=message;emit status();
}
void Player::toggle(){
    if(state.phase==PlaybackState::Ended || state.phase==PlaybackState::Failed){retry();return;}
    if(!shown)return;
    // paused represents user intent, independently of the temporary scrub hold.
    paused=!paused;
    if(!dragging&&!pendingScrub)set("pause",paused?"yes":"no");
    state.phase=paused?PlaybackState::Paused:PlaybackState::Playing;emit status();
}
void Player::beginScrub(){
    if(dragging||!shown||!state.active()||length<=0)return;
    dragging=true;
    if(!paused&&!pendingScrub)set("pause","yes");
    emit scrubChanged();
}
void Player::cancelScrub(){
    if(!dragging)return;
    dragging=false;
    if(!pendingScrub&&shown&&state.active())set("pause",paused?"yes":"no");
    emit scrubChanged();
}
void Player::endScrub(double seconds){
    if(!dragging)return;
    if(!shown||!state.active()||!std::isfinite(seconds)){cancelScrub();return;}
    dragging=false;
    sendSeek(seconds,true);
    emit scrubChanged();
}
void Player::resetScrub(){
    // Never resume a previous file in response to a late pointer release.
    scrubTimeout.stop();
    pendingScrub=0;seekAccepted=false;
    if(dragging){dragging=false;emit scrubChanged();}
}
void Player::seek(double seconds){
    if(dragging||!shown||!state.active()||!std::isfinite(seconds))return;
    sendSeek(seconds,pendingScrub!=0);
}
void Player::sendSeek(double seconds,bool fromScrub) {
    double target=qBound(0.,seconds,length>0?length:1e9);
    if(fromScrub){
        // Keep the time readout and knob stable until mpv presents the new position.
        // Distinct tokens keep replies from superseded gestures out of this request.
        pendingScrub=(1ULL<<62)|++seekSerial;
        seekAccepted=false;
        pos=target;emit progress();
        scrubTimeout.start(largeMedia?30000:12000);
    }
    auto s=QByteArray::number(target,'f',3);
    const char* cmd[]={"seek",s.constData(),"absolute+exact",nullptr};
    if(mpv_command_async(m,fromScrub?pendingScrub:0,cmd)<0){
        if(fromScrub)finishScrubSeek(false);
        return;
    }
    if(instrument)emit measure("seek-dispatch",target);
}
void Player::finishScrubSeek(bool success){
    if(!pendingScrub)return;
    pendingScrub=0;seekAccepted=false;scrubTimeout.stop();
    if(!shown||!state.active())return;
    // Do not unpause early: the previous audio buffer must not leak through.
    if(!dragging)set("pause",paused?"yes":"no");
    mpv_get_property_async(m,state.generation,"time-pos",MPV_FORMAT_DOUBLE);
    if(instrument)emit measure("scrub-settled",success?1:0);
    if(!success)emit notice("无法跳转到所选位置");
}
void Player::subtitleOffset(int percent){
    set("sub-pos",QByteArray::number(qBound(52,100-percent,100)));
}
void Player::selectTrack(bool sub,int id){
    if(!state.active())return;
    set(sub?"sid":"aid",id<=0?QByteArray("no"):QByteArray::number(id));
}
void Player::addSubtitle(QString file) {
    if(!state.loaded){emit notice("请先播放视频，再载入字幕");return;}
    auto g=state.generation;
    io.start([this,file,g]{
        auto bytes=subtitleBytes(file);
        QMetaObject::invokeMethod(this,[this,g,bytes]{
            if(!state.ready(g))return;
            if(bytes.isEmpty()||bytes.contains('\0')){emit notice("字幕无法读取或编码不受支持");return;}
            QByteArray uri="memory://"+bytes;
            const char* c[]={"sub-add",uri.constData(),"select","外挂字幕",nullptr};
            mpv_command_async(m,(1ULL<<63)|g,c);
        },Qt::QueuedConnection);
    });
}
void Player::property(mpv_event_property* p) {
    if(!state.active()||!p->data)return;
    QByteArray key(p->name);
    if(key=="video-out-params" && p->format==MPV_FORMAT_NODE && view) {
        const auto &params=*static_cast<mpv_node*>(p->data);
        auto readInt=[&](const char *name) {
            const auto *n=field(params,name);
            return n && n->format==MPV_FORMAT_INT64?int(n->u.int64):0;
        };
        QSize size(readInt("w"),readInt("h"));
        QSize display(readInt("dw"),readInt("dh"));
        if(readInt("rotate")%180){size.transpose();display.transpose();}
        view->displaySize=display;
        view->setSourceSize(size);
    } else if(key=="container-fps" && view && p->format==MPV_FORMAT_DOUBLE) {
        double fps=*static_cast<double*>(p->data);
        if(std::isfinite(fps) && fps>0)view->fps=fps;
    } else if(instrument&&key=="path") {
        auto actual=QString::fromUtf8(*static_cast<char**>(p->data));
        emit measure("sameSource",actual==Library::nativePath(path)||QDir::fromNativeSeparators(actual)==path);
    } else if(instrument&&p->format==MPV_FORMAT_INT64) {
        emit measure(key,double(*static_cast<int64_t*>(p->data)));
    } else if(instrument&&key=="avsync"){
        static QElapsedTimer throttle;
        if(!throttle.isValid()||throttle.elapsed()>500) {
            throttle.start();emit measure(key,*static_cast<double*>(p->data)*1000);
        }
    } else if(instrument&&key=="sub-text"){
        auto str=QString::fromUtf8(*static_cast<char**>(p->data));
        emit measure("caption",str.contains(QChar(0xfffd))?-1:str.size());
    } else if(key=="time-pos" || key=="duration") {
        double f=*static_cast<double*>(p->data);
        if(!std::isfinite(f)||(key=="time-pos"&&pendingScrub))return;
        if (key=="duration")length=f;else pos=f;
        if(!positionGate.isActive())positionGate.start(55);
    } else if(instrument&&key=="pause") {
        emit measure("paused-actual",*static_cast<int*>(p->data));
    } else if(key=="hwdec-current") {
        hw=QString::fromUtf8(*static_cast<char**>(p->data));emit status();
    } else if(key=="track-list") {
        auto& list=*static_cast<mpv_node*>(p->data);
        if(list.format!=MPV_FORMAT_NODE_ARRAY)return;
        QVariantList updated;
        for(int i=0;i<list.u.list->num;i++) {
            auto& n=list.u.list->values[i];
            auto type=text(n,"type");
            if(type!="sub"&&type!="audio")continue;
            auto id=field(n,"id");auto selected=field(n,"selected");
            if(!id)continue;
            QString label=text(n,"title");
            if(label.isEmpty())label=text(n,"lang");
            if(label.isEmpty())label=type=="sub"?"字幕":"音轨";
            auto num=int(id->u.int64);
            label=QString("%1    %2   ·   %3").arg(num).arg(label.left(60),text(n,"codec").toUpper());
            updated.append(QVariantMap{{"id",num},{"sub",type=="sub"},{"label",label},
                {"selected",bool(selected&&selected->u.flag)}});
        }
        streams=updated;emit tracksChanged();
    }
}
void Player::dispatch() {
    for (;;) {
        auto e=mpv_wait_event(m,0);
        switch (e->event_id) {
        case MPV_EVENT_NONE:return;
        case MPV_EVENT_COMMAND_REPLY: {
            auto g=e->reply_userdata;
            if(g&&g==pendingScrub){
                if(e->error<0)finishScrubSeek(false);
                else seekAccepted=true;
                break;
            }
            if(g==((1ULL<<63)|state.generation)) {
                emit notice(e->error<0?"字幕载入失败":"已载入外挂字幕");break;
            }
            if(!g || g!=state.generation || state.phase!=PlaybackState::Opening)break;
            if(e->error<0){fail("无法打开此视频",true);break;}
            auto id=field(static_cast<mpv_event_command*>(e->data)->result,"playlist_entry_id");
            if(!id){fail("播放引擎版本不兼容",false);break;}
            state.reply(g,id->u.int64);break;
        }
        case MPV_EVENT_START_FILE:
            state.started=static_cast<mpv_event_start_file*>(e->data)->playlist_entry_id;
            break;
        case MPV_EVENT_AUDIO_RECONFIG:
            if(instrument&&state.active())emit measure("audio-config",state.generation);
            break;
        case MPV_EVENT_VIDEO_RECONFIG:
            if(instrument&&state.active())emit measure("video-config",state.generation);
            break;
        case MPV_EVENT_FILE_LOADED:
            if(instrument&&state.active())emit measure("file-loaded",state.generation);
            if(state.active()) {
                state.loaded=true;
                mpv_get_property_async(m,state.generation,"video-out-params",MPV_FORMAT_NODE);
                mpv_get_property_async(m,state.generation,"container-fps",MPV_FORMAT_DOUBLE);
                if(instrument)mpv_get_property_async(m,state.generation,"file-size",MPV_FORMAT_INT64);
                mpv_get_property_async(m,state.generation,"duration",MPV_FORMAT_DOUBLE);
                mpv_get_property_async(m,state.generation,"track-list",MPV_FORMAT_NODE);
            }
            break;
        case MPV_EVENT_PLAYBACK_RESTART:
            if(state.active()&&state.loaded){
                if(instrument)mpv_get_property_async(m,state.generation,"stream-pos",MPV_FORMAT_INT64);
                if(pendingScrub&&seekAccepted)finishScrubSeek(true);
            }
            if(state.active()&&state.loaded&&!shown){
                if(view && view->window() && !view->window()->isExposed())backgroundStart=true;
                emit decoding();
                if(instrument)mpv_get_property_async(m,state.generation,"path",MPV_FORMAT_STRING);
                mpv_get_property_async(m,state.generation,"hwdec-current",MPV_FORMAT_STRING);
                mpv_get_property_async(m,state.generation,"video-out-params",MPV_FORMAT_NODE);
                mpv_get_property_async(m,state.generation,"container-fps",MPV_FORMAT_DOUBLE);
                if(view)view->requestFrame(state.generation);
            }
            break;
        case MPV_EVENT_GET_PROPERTY_REPLY:
            if(e->reply_userdata!=state.generation||e->error<0)break;
            [[fallthrough]];
        case MPV_EVENT_PROPERTY_CHANGE:
            property(static_cast<mpv_event_property*>(e->data));break;
        case MPV_EVENT_END_FILE: {
            auto end=static_cast<mpv_event_end_file*>(e->data);
            const bool failed=end->reason!=MPV_END_FILE_REASON_EOF||(!shown&&!backgroundStart);
            if(!state.end(end->playlist_entry_id,failed))break;
            resetScrub();
            if(failed){fail("视频损坏、被占用或格式不受支持",true);break;}
            watchdog.stop();shown=false;pos=length;emit progress();emit status();emit finished();
            break;
        }
        default:break;
        }
    }
}

