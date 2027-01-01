#pragma once
#include <QQuickFramebufferObject>
#include <atomic>
#include <mpv/client.h>

// This receiver lives longer than both the scene node and its QML item.
// Render callbacks may still arrive between QQuickItem destruction and scene-graph teardown.
class VideoBridge : public QObject {
    Q_OBJECT
public:
    std::atomic_bool pending{};
signals:
    void redraw();
    void rendered(quint64 serial);
    void glError();
    void glReady();
};

// The engine outlives the QML scene and its framebuffer renderer.
class Video : public QQuickFramebufferObject {
    Q_OBJECT
public:
    static inline std::atomic<mpv_handle*> engine{nullptr};
    static inline VideoBridge* bridge = nullptr;
    Video();
    Renderer* createRenderer() const override;
    void requestFrame(quint64 serial);
    quint64 serial = 0;
signals:
    void rendered(quint64 serial);
    void glError();
    void glReady();
};
