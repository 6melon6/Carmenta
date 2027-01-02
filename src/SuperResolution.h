#pragma once
#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>
#include <QVector4D>
#include <QSize>

// Single-image luma reconstruction. All objects are owned by the render thread.
class SuperResolution final {
public:
    enum Status { Off=0, Running=1, NoUpscale=2, OverBudget=3, Unsupported=4, Preparing=5 };
    ~SuperResolution();
    Status run(GLuint picture, QSize output, QSize source, QSize display,
               bool crop, double fps, quint64 serial, bool enabled, bool useArt, bool newFrame);
    GLuint luma() const { return textures[3]; }
    QVector4D rect() const { return frame; }
    bool animation() const { return art; }
    bool reused=false;
    double sampleMs = -1;
private:
    bool initialize();
    bool allocate(QSize size);
    void releaseImages();
    bool process(GLuint picture);
    bool tooSlow(double budget);
    QOpenGLExtraFunctions *gl = nullptr;
    QOpenGLShaderProgram kernels[3];
    GLuint textures[4]{}, buffers[14]{}, queries[4]{};
    bool inFlight[4]{};
    unsigned cursor=0;
    int pressure=0;
    bool initialized=false, failed=false, suspended=false;
    bool probing=false,art=false,validPrediction=false;
    QSize surface;
    int polls=0,trialRetries=0;
    QSize checked;
    quint64 media=0;
    double lastBudget=0;
    QSize allocated;
    QVector4D frame;
};
