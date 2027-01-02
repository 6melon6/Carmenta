#include "Video.h"
#include "SuperResolution.h"
#include <QOpenGLFramebufferObject>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <QEvent>
#include <mpv/render_gl.h>
#include <memory>

namespace {
void* getProc(void*, const char* name) {
    return reinterpret_cast<void*>(QOpenGLContext::currentContext()->getProcAddress(name));
}
void wake(void* opaque) {
    auto* item = static_cast<VideoBridge*>(opaque);
    if (!item->pending.exchange(true))
        QMetaObject::invokeMethod(item, [item] { item->pending = false; emit item->redraw(); }, Qt::QueuedConnection);
}

// One post-process pass on the render thread. The input contains only mpv's
// picture and its subtitle planes. Quick menus and the timeline are drawn later.
class ClarityPass {
    QOpenGLShaderProgram shader;
    QOpenGLVertexArrayObject vao;
    bool ready = false;
    bool initialize() {
        static constexpr char vertex[] = R"GLSL(#version 130
out vec2 uv;
void main() {
    uv = vec2(gl_VertexID == 1 ? 2.0 : 0.0, gl_VertexID == 2 ? 2.0 : 0.0);
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";
        static constexpr char fragment[] = R"GLSL(#version 130
uniform sampler2D picture;
uniform sampler2D prediction;
uniform int hasPrediction;
uniform vec4 region;
uniform vec2 stepUV;
uniform float amount;
uniform float divider;
in vec2 uv;
out vec4 color;
const vec3 weights = vec3(0.2126, 0.7152, 0.0722);
float luma(vec2 d) { return dot(texture(picture, uv + d * stepUV).rgb, weights); }
void main() {
    vec4 pixel = texture(picture, uv);
    if (uv.x < divider) { color = pixel; return; }
    float y = dot(pixel.rgb, weights);
    vec4 nearY = vec4(luma(vec2(1,0)), luma(vec2(-1,0)),
                      luma(vec2(0,1)), luma(vec2(0,-1)));
    vec4 diag = vec4(luma(vec2(1,1)), luma(vec2(-1,1)),
                     luma(vec2(1,-1)), luma(vec2(-1,-1)));
    vec4 wide = vec4(luma(vec2(2.35,0)), luma(vec2(-2.35,0)),
                     luma(vec2(0,2.35)), luma(vec2(0,-2.35)));
    float fine = dot(nearY, vec4(0.18)) + dot(diag, vec4(0.07));
    float coarse = dot(wide, vec4(0.25));
    vec4 upper = max(nearY, diag);
    vec4 lower = min(nearY, diag);
    float hi = max(y, max(max(upper.x, upper.y), max(upper.z, upper.w)));
    float lo = min(y, min(min(lower.x, lower.y), min(lower.z, lower.w)));
    float rangeY = hi - lo;
    // Suppress small fluctuations in flat regions and protect already sharp
    // transitions. Limit overshoot separately on the bright and dark sides.
    float gate = smoothstep(0.010, 0.054, rangeY)
               * (1.0 - 0.85 * smoothstep(0.44, 0.88, rangeY));
    float detail = 1.85 * (y - fine) + 0.51 * (y - coarse);
    float limit = min(0.14, 0.52 * rangeY);
    float change = clamp(detail, -min(limit, y-lo + 0.042),
                                  min(limit, hi-y + 0.042));
    float correction=amount * gate * change;
    if(hasPrediction!=0){
        vec2 p=(uv-region.xy)/region.zw;
        if(all(greaterThanEqual(p,vec2(0))) && all(lessThanEqual(p,vec2(1)))){
            float sr=texture(prediction,p).r;
            float residual=clamp(sr-y,-0.22,0.22);
            // Keep decoded colour, mix in the 2x predicted luma and retain
            // a little local contrast to help heavily blurred originals.
            if(hasPrediction==1)correction=amount*(residual+0.48*gate*change);
            else {
                // The camera model learns restoration including deblocking.
                // Limit extreme changes, especially on fine skin texture.
                float blend=amount*(1.40-0.40*amount);
                correction=blend*clamp(residual+0.18*gate*change,-0.20,0.20);
            }
        }else correction=0.0;
    }
    color = vec4(clamp(pixel.rgb + correction, 0.0, 1.0), pixel.a);
}
)GLSL";
        return shader.addShaderFromSourceCode(QOpenGLShader::Vertex, vertex)
            && shader.addShaderFromSourceCode(QOpenGLShader::Fragment, fragment)
            && shader.link() && vao.create();
    }
public:
    std::unique_ptr<QOpenGLFramebufferObject> input;
    bool prepare(const QSize &size) {
        if (!ready && !(ready = initialize())) return false;
        if (!input || input->size() != size) {
            // Do not keep a chain of intermediate targets during a resize.
            input.reset();
            input = std::make_unique<QOpenGLFramebufferObject>(size);
        }
        return input->isValid() && input->bind();
    }
    bool draw(QOpenGLFramebufferObject *output, const QSize &source, int strength, float divider, SuperResolution *sr) {
        auto *gl = QOpenGLContext::currentContext()->functions();
        if (!output->bind() || !shader.bind()) return false;
        gl->glViewport(0, 0, output->width(), output->height());
        gl->glDisable(GL_DEPTH_TEST);
        gl->glDisable(GL_BLEND);
        gl->glDisable(GL_CULL_FACE);
        gl->glDisable(GL_SCISSOR_TEST);
        gl->glDisable(GL_STENCIL_TEST);
        gl->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, input->texture());
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        float radius = 1.f;
        if (!source.isEmpty())
            radius = qBound(1.f, qMin(float(output->width()) / source.width(),
                                       float(output->height()) / source.height()), 5.f);
        // Broaden the recovery band progressively for heavily defocused material.
        radius *= 1.f + .012f * qMax(0, strength - 65);
        shader.setUniformValue("picture", 0);
        shader.setUniformValue("hasPrediction",sr?(sr->animation()?1:2):0);
        shader.setUniformValue("prediction",1);
        if(sr){
            gl->glActiveTexture(GL_TEXTURE1);
            gl->glBindTexture(GL_TEXTURE_2D,sr->luma());
            shader.setUniformValue("region",sr->rect());
            gl->glActiveTexture(GL_TEXTURE0);
        }
        shader.setUniformValue("amount", strength * .01f);
        shader.setUniformValue("divider", divider);
        shader.setUniformValue("stepUV", radius / output->width(), radius / output->height());
        vao.bind();
        gl->glDrawArrays(GL_TRIANGLES, 0, 3);
        vao.release();
        if(sr){
            gl->glActiveTexture(GL_TEXTURE1);
            gl->glBindTexture(GL_TEXTURE_2D,0);
            gl->glActiveTexture(GL_TEXTURE0);
        }
        gl->glBindTexture(GL_TEXTURE_2D, 0);
        shader.release();
        return true;
    }
};
class TextureRenderer final : public QQuickFramebufferObject::Renderer {

    mpv_render_context* context = nullptr;
    quint64 request = 0, sent = 0;
    bool attempted = false;
    int strength = 0;
    float divider = 0;
    bool disabled = false;
    QSize source;
    QSize display;
    bool ai=false,crop=false,art=false;
    double fps=30;
    const bool instrument=!qEnvironmentVariableIsEmpty("CARMENTA_PROBE");
    SuperResolution sr;
    int reported=-1;
    quint64 lastRequest=0;
    std::unique_ptr<ClarityPass> clarity;
    void bypass() {
        clarity.reset();
        disabled = true;
        emit Video::bridge->clarityUnavailable();
    }
public:
    void synchronize(QQuickFramebufferObject* object) override {
        auto *video = static_cast<Video*>(object);
        request = video->serial;
        strength = video->strength();
        divider = float(video->divider());
        source = video->sourceSize();
        display=video->displaySize;
        ai=video->ai();
        art=video->animationModel();
        crop=video->crop;
        fps=video->fps*video->rate;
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
        const auto flags=mpv_render_context_update(context);
        auto* fbo = framebufferObject();
        if (strength && !disabled && fbo->width() > 2 && fbo->height() > 2) {
            if (!clarity) clarity = std::make_unique<ClarityPass>();
            if (!clarity->prepare(fbo->size())) bypass();
        } else if(clarity) {
            // Release the picture, keep the compiled shader for the next toggle.
            clarity->input.reset();
        }
        const bool filtering=clarity && clarity->input;
        if (!filtering) fbo->bind();
        auto *dest = filtering ? clarity->input.get() : fbo;
        // The previous surface's viewport can still refer to a smaller window.
        auto *gl = QOpenGLContext::currentContext()->functions();
        gl->glDisable(GL_SCISSOR_TEST);
        gl->glViewport(0,0,dest->width(),dest->height());
        mpv_opengl_fbo target{int(dest->handle()), fbo->width(), fbo->height(), 0};
        int noWait = 0;
        mpv_render_param params[] = {{MPV_RENDER_PARAM_OPENGL_FBO, &target},
            {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &noWait}, {}};
        auto ok = mpv_render_context_render(context, params);
        if(filtering)QQuickOpenGLUtils::resetOpenGLState();
        const auto state=sr.run(dest->texture(),fbo->size(),source,display,crop,fps,request,
                                ai && filtering && ok>=0, art, flags & MPV_RENDER_UPDATE_FRAME);
        if(state!=reported || request!=lastRequest) {
            reported=state; lastRequest=request;
            emit Video::bridge->aiState(state,request);
        }
        if(instrument && sr.reused)emit Video::bridge->reusePrediction();
        if(instrument && sr.sampleMs>=0)emit Video::bridge->inference(sr.sampleMs);
        if(state==SuperResolution::Preparing && !source.isEmpty() && request){
            // Paused video has no decoder wakeups to finish a pending GPU probe.
            QTimer::singleShot(28,Video::bridge,&VideoBridge::redraw);
        }
        if (filtering) {
            if (ok<0 || !clarity->draw(fbo, source, strength, divider,state==SuperResolution::Running?&sr:nullptr)) {
                bypass();
                fbo->bind();
                target.fbo = int(fbo->handle());
                ok = mpv_render_context_render(context, params);
            }
        }
        QQuickOpenGLUtils::resetOpenGLState();
        if(ok<0 && request)emit Video::bridge->renderError(request);
        if (ok >= 0 && request && request != sent) {
            sent = request;
            emit Video::bridge->rendered(sent);
        }
    }
};
}
Video::Video() {
    setMirrorVertically(false);
    setTextureFollowsItemSize(true);
    settle.setSingleShot(true);
    settle.setInterval(90);
    connect(&settle,&QTimer::timeout,this,[this]{
        if(window() && window()->isExposed() && isVisible() && serial)update();
    });
    connect(this,&QQuickItem::windowChanged,this,[this](QQuickWindow *w){
        if(w)w->installEventFilter(this);
    });
    connect(bridge,&VideoBridge::redraw,this,[this]{ update(); });
    connect(bridge,&VideoBridge::aiState,this,[this](int value,quint64 request){
        if(request==serial && stage!=value){stage=value;emit aiStatusChanged();}
    },Qt::QueuedConnection);
    connect(bridge,&VideoBridge::glReady,this,&Video::glReady,Qt::QueuedConnection);
    connect(bridge,&VideoBridge::glError,this,&Video::glError,Qt::QueuedConnection);
    connect(bridge,&VideoBridge::renderError,this,[this](quint64 request){
        if(request==serial)emit renderError(request);
    },Qt::QueuedConnection);
    connect(bridge,&VideoBridge::rendered,this,&Video::rendered,Qt::QueuedConnection);
    connect(bridge,&VideoBridge::clarityUnavailable,this,[this]{
        available=false;emit supportedChanged();update();
    },Qt::QueuedConnection);
}
bool Video::eventFilter(QObject *watched, QEvent *event) {
    if (watched==window() && serial && isVisible()) {
        switch(event->type()) {
        case QEvent::Resize:
        case QEvent::DevicePixelRatioChange:
        case QEvent::Expose:
        case QEvent::WindowStateChange:
            // mpv may have no new decoded frames to wake us while paused.
            // Request an immediate redraw and one when native sizing settles.
            update();
            settle.start();
            break;
        default: break;
        }
    }
    return QQuickFramebufferObject::eventFilter(watched,event);
}
void Video::setAi(bool value) {
    if(aiOn!=value) {aiOn=value;emit aiChanged();update();}
}
void Video::setStrength(int value) {
    value=qBound(0,value,100);
    if(amount!=value) { amount=value; emit tuningChanged(); update(); }
}
void Video::setDivider(double value) {
    value=qBound(0.,value,1.);
    if(split!=value) { split=value; emit tuningChanged(); update(); }
}
void Video::setSourceSize(QSize size) {
    if(source!=size) { source=size; if(amount)update(); }
}
QQuickFramebufferObject::Renderer* Video::createRenderer() const { return new TextureRenderer; }
void Video::requestFrame(quint64 s) { serial = s; update(); }
