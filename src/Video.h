#pragma once
#include <QQuickFramebufferObject>
#include <QTimer>
#include <atomic>
#include <mpv/client.h>

// This receiver lives longer than both the scene node and its QML item.
// Render callbacks may still arrive between QQuickItem destruction and scene-graph teardown.
class VideoBridge : public QObject {
    Q_OBJECT
public:
    std::atomic_bool pending{};
signals:
    void aiState(int state,quint64 serial);
    void inference(double milliseconds);
    void reusePrediction();
    void redraw();
    void rendered(quint64 serial);
    void renderError(quint64 serial);
    void glError();
    void glReady();
    void clarityUnavailable();
};

// The engine outlives the QML scene and its framebuffer renderer.
class Video : public QQuickFramebufferObject {
    Q_OBJECT
    Q_PROPERTY(int strength READ strength WRITE setStrength NOTIFY tuningChanged)
    Q_PROPERTY(double divider READ divider WRITE setDivider NOTIFY tuningChanged)
    Q_PROPERTY(bool supported READ supported NOTIFY supportedChanged)
    Q_PROPERTY(bool ai READ ai WRITE setAi NOTIFY aiChanged)
    Q_PROPERTY(bool animationModel READ animationModel WRITE setAnimationModel NOTIFY modelChanged)
    Q_PROPERTY(int aiStatus READ aiStatus NOTIFY aiStatusChanged)
public:
    static inline std::atomic<mpv_handle*> engine{nullptr};
    static inline VideoBridge* bridge = nullptr;
    Video();
    Renderer* createRenderer() const override;
    void requestFrame(quint64 serial);
    int strength() const { return amount; }
    double divider() const { return split; }
    bool supported() const { return available; }
    bool ai() const { return aiOn; }
    int aiStatus() const {return stage;}
    void setAi(bool value);
    bool animationModel() const { return art; }
    void setAnimationModel(bool v) {
        if(art!=v){ art=v; emit modelChanged(); if(aiOn)update(); }
    }
    QSize displaySize;
    bool crop = false;
    double fps=30, rate=1;
    void setStrength(int value);
    void setDivider(double value);
    void setSourceSize(QSize size);
    bool eventFilter(QObject *watched, QEvent *event) override;
    QSize sourceSize() const { return source; }
    quint64 serial = 0;
signals:
    void rendered(quint64 serial);
    void renderError(quint64 serial);
    void glError();
    void glReady();
    void tuningChanged();
    void supportedChanged();
    void aiChanged();
    void modelChanged();
    void aiStatusChanged();
private:
    bool available = true;
    bool aiOn=false,art=false;
    int stage=0;
    int amount = 0;
    double split = 0;
    QSize source;
    QTimer settle;
};
