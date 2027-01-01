#include "Video.h"
#include <QOpenGLFramebufferObject>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QQuickOpenGLUtils>
#include <mpv/render_gl.h>

namespace {
void* getProc(void*, const char* name) {
    return reinterpret_cast<void*>(QOpenGLContext::currentContext()->getProcAddress(name));
}
void wake(void* opaque) {
    auto* item = static_cast<VideoBridge*>(opaque);
    if (!item->pending.exchange(true))
        QMetaObject::invokeMethod(item, [item] { item->pending = false; emit item->redraw(); }, Qt::QueuedConnection);
}
class TextureRenderer final : public QQuickFramebufferObject::Renderer {

    mpv_render_context* context = nullptr;
    quint64 request = 0, sent = 0;
    bool attempted = false;
public:
    void synchronize(QQuickFramebufferObject* object) override {
        request = static_cast<Video*>(object)->serial;
    }
    ~TextureRenderer() override {
        if (context) {
            mpv_render_context_set_update_callback(context, nullptr, nullptr);
            mpv_render_context_free(context);
        }
    }
    void render() override {
        if(!Video::engine)return;
        if (!attempted) {
            attempted = true;
            mpv_opengl_init_params gl{getProc, nullptr};
            mpv_render_param setup[] = {
                {MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_OPENGL)},
                {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl}, {}
            };
            if (mpv_render_context_create(&context, Video::engine, setup) < 0) {
                emit Video::bridge->glError();
                return;
            }
            mpv_render_context_set_update_callback(context, wake, Video::bridge);
            emit Video::bridge->glReady();
        }
        if (!context) return;
        mpv_render_context_update(context);
        auto* fbo = framebufferObject();
        mpv_opengl_fbo target{int(fbo->handle()), fbo->width(), fbo->height(), 0};
        int noWait = 0;
        mpv_render_param params[] = {{MPV_RENDER_PARAM_OPENGL_FBO, &target},
            {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &noWait}, {}};
        auto ok = mpv_render_context_render(context, params);
        QQuickOpenGLUtils::resetOpenGLState();
        if (ok >= 0 && request && request != sent) {
            sent = request;
            emit Video::bridge->rendered(sent);
        }
    }
};
}
Video::Video() {
    setMirrorVertically(false);
    connect(bridge,&VideoBridge::redraw,this,[this]{ update(); });
    connect(bridge,&VideoBridge::glReady,this,&Video::glReady,Qt::QueuedConnection);
    connect(bridge,&VideoBridge::glError,this,&Video::glError,Qt::QueuedConnection);
    connect(bridge,&VideoBridge::rendered,this,&Video::rendered,Qt::QueuedConnection);
}
QQuickFramebufferObject::Renderer* Video::createRenderer() const { return new TextureRenderer; }
void Video::requestFrame(quint64 s) { serial = s; update(); }
