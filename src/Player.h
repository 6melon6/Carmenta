#pragma once
#include "PlaybackState.h"
#include <QObject>
#include <QTimer>
#include <QThreadPool>
#include <QVariantList>
#include <QElapsedTimer>
#include <atomic>
#include <memory>
#include <mpv/client.h>
class Video;
class Player final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool prepared READ prepared NOTIFY activated)
    Q_PROPERTY(int phase READ phase NOTIFY status)
    Q_PROPERTY(bool hasMedia READ hasMedia NOTIFY status)
    Q_PROPERTY(bool visibleFrame READ visibleFrame NOTIFY status)
    Q_PROPERTY(bool scrubbing READ scrubbing NOTIFY scrubChanged)
    Q_PROPERTY(QString name READ name NOTIFY status)
    Q_PROPERTY(bool renaming READ renaming NOTIFY renameBusyChanged)
    Q_PROPERTY(QString fault READ fault NOTIFY status)
    Q_PROPERTY(QString decoder READ decoder NOTIFY status)
    Q_PROPERTY(bool hardware READ hardware WRITE setHardware NOTIFY status)
    Q_PROPERTY(bool fill READ fill WRITE setFill NOTIFY settings)
    Q_PROPERTY(double position READ position NOTIFY progress)
    Q_PROPERTY(double duration READ duration NOTIFY progress)
    Q_PROPERTY(double speed READ speed WRITE setSpeed NOTIFY settings)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY settings)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY settings)
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY tracksChanged)
    Q_PROPERTY(bool reduced READ reduced WRITE setReduced NOTIFY settings)
    Q_PROPERTY(bool systemReduced READ systemReduced NOTIFY settings)
public:
    explicit Player(QObject* parent=nullptr);
    ~Player() override;
    void attach(Video* video);
    void shutdown();
    bool prepared() const {return m!=nullptr;}
    Q_INVOKABLE void prepare();
    int phase() const {return state.phase;}
    bool hasMedia() const {return !path.isEmpty();}
    bool visibleFrame() const {return shown;}
    bool scrubbing() const {return dragging;}
    QString name() const {return path.section('/',-1);}
    bool renaming() const {return renameInProgress;}
    Q_INVOKABLE void renameVideo(const QString& stem);
    QString fault() const {return error;}
    QString decoder() const {return hw;}
    bool hardware() const {return preferHw;}
    bool fill() const {return crop;}
    void setFill(bool value);
    double position() const {return pos;}
    double duration() const {return length;}
    double speed() const {return rate;}
    bool muted() const {return mute;}
    int volume() const {return level;}
    QVariantList tracks() const {return streams;}
    bool reduced() const {return reduce;}
    bool systemReduced() const {return noMotion;}
    Q_INVOKABLE void systemMotion();
    void setHardware(bool v);
    void setVolume(int v);
    void setMuted(bool v);
    void setSpeed(double v);
    void setReduced(bool v);
    void play(QString file);
    void addSubtitle(QString file);
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void retry();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void beginScrub();
    Q_INVOKABLE void endScrub(double seconds);
    Q_INVOKABLE void cancelScrub();
    Q_INVOKABLE void subtitleOffset(int percent);
    Q_INVOKABLE void selectTrack(bool sub,int id);
    quint64 serial() const {return state.generation;}
signals:
    void status();
    void renameBusyChanged();
    void renamed(QString oldPath,QString newPath);
    void renameResult(QString problem);
    void activated();
    void progress();
    void scrubChanged();
    void settings();
    void tracksChanged();
    void notice(QString message);
    void finished();
    void stopped();
    void activating();
    void firstFrame();
    void decoding();
    void measure(QByteArray label,double number);
private:
    PlaybackState state;
    mpv_handle* m = nullptr;
    std::shared_ptr<mpv_handle> core;
    bool backgroundStart=false, largeMedia=false;
    bool preparing=false, graphicsReady=false, closing=false;
    void bindEngine();
    void submit();
    Video* view = nullptr;
    QString path, error, hw;
    bool preferHw=true, mute=false, shown=false, reduce=false, noMotion=false, paused=false;
    int level=60;
    bool crop=false;
    double pos=0,length=0,rate=1;
    bool dragging=false, seekAccepted=false;
    quint64 seekSerial=0, pendingScrub=0;
    QVariantList streams;
    QTimer positionGate,scrubTimeout,watchdog;
    QThreadPool io, renameIO;
    QByteArray fileIdentity;
    bool renameInProgress=false;
    std::atomic_bool pending{};
    void issue(bool software);
    void fail(QString message, bool fallback);
    void dispatch();
    void set(const char* key,QByteArray value);
    void property(mpv_event_property* p);
    void sendSeek(double seconds, bool fromScrub);
    void finishScrubSeek(bool success);
    void resetScrub();
    bool instrument=false;
};
