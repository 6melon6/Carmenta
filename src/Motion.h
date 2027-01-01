#pragma once
#include <QAbstractAnimation>
#include <QElapsedTimer>
#include <QQuickPaintedItem>

class Spring : public QAbstractAnimation {
    Q_OBJECT
    Q_PROPERTY(double target READ target WRITE setTarget NOTIFY targetChanged)
    Q_PROPERTY(double value READ value NOTIFY valueChanged)
    Q_PROPERTY(int kind MEMBER kind)
    Q_PROPERTY(bool reduced MEMBER reduced)
public:
    Spring(QObject* p=nullptr): QAbstractAnimation(p) {}
    double target() const { return goal; }
    double value() const { return x; }
    int duration() const override { return -1; }
    void setTarget(double);
    Q_INVOKABLE void snap(double position);
    Q_INVOKABLE void release(double position,double velocity,double target);
    int kind = 0; // touch, panel, drop, fade
    bool reduced = false;
signals:
    void valueChanged();
    void targetChanged();
protected:
    void updateCurrentTime(int) override;
private:
    QElapsedTimer clock;
    double x=0, v=0, goal=0, origin=0, elapsed=0;
};

class Glyph : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString shape MEMBER shape NOTIFY changed)
    Q_PROPERTY(QColor ink MEMBER ink NOTIFY changed)
    Q_PROPERTY(double morph MEMBER morph NOTIFY changed)
public:
    Glyph();
    void paint(QPainter*) override;
    QString shape;
    QColor ink=Qt::white;
    double morph=0;
signals:
    void changed();
};
