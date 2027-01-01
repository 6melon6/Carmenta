#include "SuperResolution.h"
#include "ArtWeights.h"
#include <QOpenGLContext>
#include <algorithm>
#include <cmath>

namespace {
// Exact layer and channel layout of ArtCNN C4F16 DS. Each native grid cell
// stores four RGBA16F texels for 16 channels. The output is single-channel
// 2x luma. Three kernels share all seven sets of trained parameters.
// Each 8x8 workgroup reuses a 10x10 tile with zero-padded halo. Compile
// constant coefficient offsets so the inner products need no dynamic UBO
// addressing. Output lanes are grouped in increasing order of x, then y.
constexpr char network[] = R"GLSL(
layout(local_size_x=8,local_size_y=8) in;
layout(binding=0) uniform sampler2D inputMap;
layout(binding=1) uniform sampler2D skipMap;
layout(std140,binding=2) uniform Weights { vec4 w[580]; };
uniform ivec2 nativeSize;
uniform vec4 frame;
uniform bool relu;
#ifdef LAST
layout(r16f,binding=0) writeonly uniform image2D dest;
#else
layout(rgba16f,binding=0) writeonly uniform image2D dest;
#endif
#ifdef FIRST
shared float tile[100];
float lumaAt(vec2 uv){
    return dot(textureLod(inputMap,uv,0.0).rgb,vec3(0.2126,0.7152,0.0722));
}
float restore(vec2 uv){
    vec2 stepUV=frame.zw/vec2(nativeSize);
    float center=lumaAt(uv);
    vec2 dx=vec2(stepUV.x,0.0),dy=vec2(0.0,stepUV.y);
    vec4 n=vec4(lumaAt(uv+dx),lumaAt(uv-dx),lumaAt(uv+dy),lumaAt(uv-dy));
    vec4 delta=abs(n-center);
    float edge=max(max(delta.x,delta.y),max(delta.z,delta.w));
    float gain=smoothstep(0.015,0.065,edge)*(1.0-smoothstep(0.20,0.49,edge));
    float detail=clamp(0.85*(center-dot(n,vec4(0.25))),-0.06,0.06);
    return clamp(center+gain*detail,0.0,1.0);
}
#else
shared vec4 tile[400];
#endif
mat4 matrixAt(int k){return mat4(w[k],w[k+1],w[k+2],w[k+3]);}
void main(){
    for(int i=int(gl_LocalInvocationIndex);i<100;i+=64){
        ivec2 q=ivec2(gl_WorkGroupID.xy)*8+ivec2(i%10,i/10)-1;
        bool outside=any(lessThan(q,ivec2(0))) || any(greaterThanEqual(q,nativeSize));
#ifdef FIRST
        vec2 uv=frame.xy + ((vec2(q)+0.5)/vec2(nativeSize))*frame.zw;
        tile[i]=outside?0.0:restore(uv);
#else
        for(int t=0;t<4;t++) {
            ivec2 pos=q*2+ivec2(t&1,t>>1);
            vec4 f=outside?vec4(0):texelFetch(inputMap,pos,0);
#ifdef LAST
            if(!outside)f+=texelFetch(skipMap,pos,0);
#endif
            tile[i+100*t]=f;
        }
#endif
    }
    barrier();
    ivec2 p=ivec2(gl_GlobalInvocationID.xy);
    if(any(greaterThanEqual(p,nativeSize)))return;
    int j=int(gl_LocalInvocationID.x+10u*gl_LocalInvocationID.y);
    vec4 a=w[0];
#ifndef LAST
    vec4 b=w[1],c=w[2],d=w[3];
#endif
#ifdef FIRST
#define TAP(i,k) {float f=tile[j+i];a+=w[k]*f;b+=w[k+1]*f;c+=w[k+2]*f;d+=w[k+3]*f;}
#elif defined(LAST)
#define TAP(i,k) a+=matrixAt(k)*tile[j+i];
#else
#define TAP(i,k) {vec4 f=tile[j+i];a+=matrixAt(k)*f;b+=matrixAt(k+4)*f;c+=matrixAt(k+8)*f;d+=matrixAt(k+12)*f;}
#endif
    /* TAPS */
#ifdef LAST
    a=clamp(a,0.0,1.0);
    imageStore(dest,p*2,vec4(a.x));
    imageStore(dest,p*2+ivec2(1,0),vec4(a.y));
    imageStore(dest,p*2+ivec2(0,1),vec4(a.z));
    imageStore(dest,p*2+ivec2(1,1),vec4(a.w));
#else
    if(relu){ a=max(a,0.0); b=max(b,0.0); c=max(c,0.0); d=max(d,0.0); }
    imageStore(dest,p*2,a);
    imageStore(dest,p*2+ivec2(1,0),b);
    imageStore(dest,p*2+ivec2(0,1),c);
    imageStore(dest,p*2+ivec2(1,1),d);
#endif
}
)GLSL";
}

SuperResolution::~SuperResolution() {
    if(!gl)return;
    releaseImages();
    gl->glDeleteBuffers(7,buffers);
    gl->glDeleteQueries(4,queries);
}
bool SuperResolution::initialize() {
    auto *ctx=QOpenGLContext::currentContext();
    if(!ctx || ctx->isOpenGLES() || ctx->format().version()<qMakePair(4,3))return false;
    gl=ctx->extraFunctions();
    const char *defines[]={"#define FIRST\n","","#define LAST\n"};
    for(int i=0;i<3;++i) {
        QByteArray taps;
        int k=(i==2)?1:4;
        for(int y=0;y<3;++y)for(int x=0;x<3;++x)for(int t=0;t<(i==0?1:4);++t) {
            taps+="TAP("+QByteArray::number(10*y+x+100*t)+","+QByteArray::number(k)+")\n";
            k+=i==1?16:4;
        }
        auto code=QByteArray(network).replace("/* TAPS */",taps);
        if(!kernels[i].addShaderFromSourceCode(QOpenGLShader::Compute,
            QByteArray("#version 430 core\n")+defines[i]+code) || !kernels[i].link())return false;
    }
    static_assert(sizeof(artcnn::weights)==12340*sizeof(float));
    gl->glGenBuffers(7,buffers);
    gl->glGenQueries(4,queries);
    for(int i=0;i<7;++i){
        gl->glBindBuffer(GL_UNIFORM_BUFFER,buffers[i]);
        const int count=i==0?40:(i==6?145:580);
        gl->glBufferData(GL_UNIFORM_BUFFER,580*16,nullptr,GL_STATIC_DRAW);
        gl->glBufferSubData(GL_UNIFORM_BUFFER,0,count*16,artcnn::weights+4*artcnn::offsets[i]);
    }
    gl->glBindBuffer(GL_UNIFORM_BUFFER,0);
    return gl->glGetError()==GL_NO_ERROR;
}
void SuperResolution::releaseImages() {
    if(!gl || !textures[0])return;
    gl->glDeleteTextures(4,textures);
    std::fill_n(textures,4,0u);
    allocated={};
}
bool SuperResolution::allocate(QSize size) {
    if(allocated==size)return true;
    releaseImages();
    gl->glGenTextures(4,textures);
    gl->glActiveTexture(GL_TEXTURE0);
    for(int i=0;i<4;++i) {
        gl->glBindTexture(GL_TEXTURE_2D,textures[i]);
        gl->glTexStorage2D(GL_TEXTURE_2D,1,i==3?GL_R16F:GL_RGBA16F,2*size.width(),2*size.height());
        gl->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,i==3?GL_LINEAR:GL_NEAREST);
        gl->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,i==3?GL_LINEAR:GL_NEAREST);
        gl->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        gl->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    }
    gl->glBindTexture(GL_TEXTURE_2D,0);
    if(gl->glGetError()!=GL_NO_ERROR)return false;
    allocated=size;
    return true;
}

bool SuperResolution::process(GLuint picture) {
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D,picture);
    gl->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    GLuint input=picture;
    bool ok=true;
    for(int i=0;i<7;++i) {
        auto &kernel=kernels[i==0?0:(i==6?2:1)];
        if(!kernel.bind()){ok=false;break;}
        const auto output=textures[i==0?0:(i==6?3:((i&1)?1:2))];
        if(i==6) {
            gl->glActiveTexture(GL_TEXTURE1);
            gl->glBindTexture(GL_TEXTURE_2D,textures[0]);
            gl->glActiveTexture(GL_TEXTURE0);
        }
        gl->glBindTexture(GL_TEXTURE_2D,input);
        gl->glBindBufferBase(GL_UNIFORM_BUFFER,2,buffers[i]);
        gl->glBindImageTexture(0,output,0,GL_FALSE,0,GL_WRITE_ONLY,i==6?GL_R16F:GL_RGBA16F);
        gl->glUniform2i(kernel.uniformLocation("nativeSize"),allocated.width(),allocated.height());
        if(i==0)kernel.setUniformValue("frame",frame);
        if(i!=6)kernel.setUniformValue("relu",int(i>=1 && i<=4));
        gl->glDispatchCompute((allocated.width()+7)/8,(allocated.height()+7)/8,1);
        gl->glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT|GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
        input=output;
    }
    gl->glUseProgram(0);
    gl->glBindBufferBase(GL_UNIFORM_BUFFER,2,0);
    gl->glBindImageTexture(0,0,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA16F);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D,0);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D,0);
    return ok && gl->glGetError()==GL_NO_ERROR;
}

// Query results are polled four submissions later. Never block for a GPU
// readback. Require sustained pressure before bypassing inference for a clip.
bool SuperResolution::tooSlow(double budget) {
    if(!inFlight[cursor])return false;
    GLuint done=0;
    gl->glGetQueryObjectuiv(queries[cursor],GL_QUERY_RESULT_AVAILABLE,&done);
    if(done) {
        GLuint ns=0;
        gl->glGetQueryObjectuiv(queries[cursor],GL_QUERY_RESULT,&ns);
        sampleMs=ns/1e6;
        inFlight[cursor]=false;
    }
    pressure=std::max(0,pressure+(!done || sampleMs>budget?2:-1));
    return pressure>=10;
}
SuperResolution::Status SuperResolution::run(GLuint picture,QSize output,QSize source,QSize display,
                                              bool crop,double fps,quint64 serial,bool enabled) {
    sampleMs=-1;
    const double budget=std::clamp(650.0/std::max(1.,fps),4.,26.);
    if(!enabled && !media)return Off;
    if(!enabled || media!=serial || budget>lastBudget*1.15) {
        suspended=false;
        probing=false;
        checked={};
        pressure=0;
        media=enabled?serial:0;
        if(gl && initialized) {
            gl->glDeleteQueries(4,queries);
            gl->glGenQueries(4,queries);
            std::fill_n(inFlight,4,false);
        }
    }
    lastBudget=budget;
    if(!enabled || source.isEmpty() || !serial) {
        releaseImages();
        return enabled?Preparing:Off;
    }
    if(failed)return Unsupported;
    if(display.isEmpty())display=source;
    const double sx=double(output.width())/display.width(), sy=double(output.height())/display.height();
    const double scale=crop?std::max(sx,sy):std::min(sx,sy);
    const float w=float(scale/sx),h=float(scale/sy);
    frame=QVector4D((1-w)/2,(1-h)/2,w,h);
    if(qint64(source.width())*source.height()>1280*720 || source.width()>1536 || source.height()>1536 ||
       std::min(w*output.width()/source.width(),h*output.height()/source.height())<1.20f) {
        releaseImages();return NoUpscale;
    }
    if(suspended)return OverBudget;
    // Errors from other renderers sharing this context do not describe our
    // shaders. Bound the drain in case the context itself has been lost.
    auto *current=QOpenGLContext::currentContext()->functions();
    for(int i=0;i<8 && current->glGetError()!=GL_NO_ERROR;++i){}
    if(!initialized && !(initialized=initialize())){failed=true;return Unsupported;}
    // Before committing to a large input, time a small pass and display the
    // ordinary enhanced frame meanwhile. Never show a partial prediction.
    constexpr QSize trial{384,216};
    const int area=source.width()*source.height();
    if(checked!=source && area>230400 && !inFlight[cursor]) {
        if(!probing){
            if(!allocate(trial)){releaseImages();failed=true;return Unsupported;}
            gl->glBeginQuery(GL_TIME_ELAPSED,queries[cursor]);
            bool ok=process(picture);
            gl->glEndQuery(GL_TIME_ELAPSED);
            if(!ok){releaseImages();failed=true;return Unsupported;}
            probing=true;
            polls=0;
            return Preparing;
        }
        GLuint done=0,ns=0;
        gl->glGetQueryObjectuiv(queries[cursor],GL_QUERY_RESULT_AVAILABLE,&done);
        if(!done && ++polls<6)return Preparing;
        if(done)gl->glGetQueryObjectuiv(queries[cursor],GL_QUERY_RESULT,&ns);
        probing=false;
        checked=source;
        const double estimate=ns/1e6*area/(trial.width()*trial.height());
        if(!done || estimate>1.3*budget) {
            suspended=true;releaseImages();return OverBudget;
        }
    }
    probing=false;
    checked=source;
    if(tooSlow(budget)) {
        suspended=true;releaseImages();return OverBudget;
    }
    if(!allocate(source)){releaseImages();failed=true;return Unsupported;}
    const bool timed=!inFlight[cursor];
    if(timed)gl->glBeginQuery(GL_TIME_ELAPSED,queries[cursor]);
    const bool ok=process(picture);
    if(timed) {
        gl->glEndQuery(GL_TIME_ELAPSED);
        inFlight[cursor]=true;
    }
    cursor=(cursor+1)%4;
    if(!ok){releaseImages();failed=true;return Unsupported;}
    return Running;
}
