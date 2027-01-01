#include "Motion.h"
#include <QPainter>
#include <QPainterPath>
#include <cmath>

void Spring::snap(double p) {
    stop(); x=goal=p; v=0; emit targetChanged(); emit valueChanged();
}
void Spring::release(double p,double velocity,double to) {
    stop(); x=p; v=velocity; origin=x; elapsed=0; goal=to;
    clock.start(); emit targetChanged(); emit valueChanged(); start();
}
void Spring::setTarget(double to) {
    if (goal==to) return;
    if (state()==Running) updateCurrentTime(0);
    release(x,v,to);
}
void Spring::updateCurrentTime(int) {
    double dt=clock.nsecsElapsed()/1e9;
    clock.restart();
    elapsed+=dt;
    if (reduced) {
        double f=qBound(0.,elapsed/.105,1.);
        x=origin+(goal-origin)*(1-(1-f)*(1-f));
        v=0;
    } else {
        // Analytic underdamped oscillator, velocity is continuous across retargets.
        const double z=kind==1?.91:kind==2?.84:kind==3?.96:.78;
        const double w=kind==1?15:kind==2?21:kind==3?28:25;
        const double a=z*w, b=w*std::sqrt(1-z*z), e=std::exp(-a*dt);
        double d=x-goal, c=std::cos(b*dt), s=std::sin(b*dt);
        x=goal+e*(d*c+(v+a*d)*s/b);
        v=e*(v*c-(a*v+w*w*d)*s/b);
    }
    if ((std::abs(goal-x)<.0006 && std::abs(v)<.012) || elapsed>(reduced?.11:kind==1?.55:.46)){
        x=goal; v=0; stop();
    }
    emit valueChanged();
}
Glyph::Glyph() {
    setAntialiasing(true);
    connect(this,&Glyph::changed,this,[this]{ update(); });
}
void Glyph::paint(QPainter* p) {
    p->setRenderHint(QPainter::Antialiasing);
    p->scale(width()/24.,height()/24.);
    p->setPen(QPen(ink,1.75,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);
    auto line=[&](double a,double b,double c,double d) {p->drawLine(QLineF(a,b,c,d));};
    auto poly=[&](std::initializer_list<QPointF> pts){p->drawPolyline(pts.begin(),int(pts.size()));};
    auto circle=[&](double a,double b,double r){p->drawEllipse(QPointF(a,b),r,r);};
    auto round=[&](double x,double y,double w,double h,double r){p->drawRoundedRect(QRectF(x,y,w,h),r,r);};
    auto fill=[&](){p->setBrush(ink);p->setPen(Qt::NoPen);};
    auto s=shape;
    if(s=="carmenta") {
        p->setPen(Qt::NoPen);
        QLinearGradient g(3,2,20,22);
        g.setColorAt(0,QColor("#baf9d5"));g.setColorAt(.52,QColor("#8de6c1"));g.setColorAt(1,QColor("#54ccb1"));
        p->setPen(QPen(QBrush(g),4.15,Qt::SolidLine,Qt::RoundCap));
        p->drawArc(QRectF(3.1,3.35,17.3,17.3),40*16,280*16);
        QPainterPath mark;
        mark.moveTo(10,8.7);mark.quadTo(10,7.35,11.28,8.02);
        mark.lineTo(17.2,11.2);mark.quadTo(18.6,12,17.2,12.8);
        mark.lineTo(11.28,15.98);mark.quadTo(10,16.65,10,15.3);
        mark.closeSubpath();p->fillPath(mark,QColor("#8de6c1"));
        return;
    }
    if(s=="play") {
        auto t=qBound(0.,morph,1.);
        p->setPen(QPen(ink,1.65,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p->setBrush(ink);
        double mid=12.1-2.8*t, inner=12.1+2.6*t;
        p->drawPolygon(QPolygonF{{6.6,4.3},{mid,7.4-3.1*t},{mid,16.6+3.1*t},{6.6,19.7}});
        p->drawPolygon(QPolygonF{{inner,7.4-3.1*t},{20-2.5*t,12-7.7*t},{20-2.5*t,12+7.7*t},{inner,16.6+3.1*t}});
    } else if(s=="next"||s=="prev") {
        if(s=="prev"){p->translate(24,0);p->scale(-1,1);}
        line(18.3,5.4,18.3,18.6);
        p->setBrush(ink);p->drawPolygon(QPolygonF{{5.8,5.9},{15,12},{5.8,18.1}});
    } else if(s=="stop") {fill();round(5,5,14,14,3);}
    else if(s=="folder") {
        QPainterPath path;path.moveTo(3,17.7);path.lineTo(3,6.5);path.quadTo(3,4.5,5,4.5);path.lineTo(9.5,4.5);
        path.lineTo(12,7.2);path.lineTo(19.5,7.2);path.quadTo(21,7.2,21,9);path.lineTo(21,17.7);
        path.quadTo(21,19.5,19,19.5);path.lineTo(5,19.5);path.quadTo(3,19.5,3,17.7);p->drawPath(path);line(3.4,10,20.6,10);
    } else if(s=="disk") { round(2.6,5.2,18.8,13.6,3);line(3,13,21,13);line(16,16,17.5,16);}
    else if(s=="queue") {line(3,5.5,20,5.5);line(3,12,12,12);line(3,18.5,10,18.5);p->setBrush(ink);p->drawPolygon(QPolygonF{{16,10.8},{21,14.5},{16,18.2}});}
    else if(s=="list"){for(int i:{6,12,18}){line(3,i,4,i);line(8,i,21,i);}}
    else if(s=="grid"){for(int x:{4,14})for(int y:{4,14})round(x,y,6,6,1.4);}
    else if(s=="grip"){fill();for(int x:{9,15})for(int y:{6,12,18})circle(x,y,1.3);}
    else if(s=="volume"||s=="muted") {
        poly({{11,5},{6,9},{3,9},{3,15},{6,15},{11,19},{11,5}});
        if(s=="volume"){p->drawArc(QRectF(7,6.7,10,10.6),-700,1400);p->drawArc(QRectF(3,3,18,18),-660,1320);}
        else {line(15,9,21,15);line(15,15,21,9);}
    } else if(s=="fit"){
        round(2,5,20,14,2.5);
        line(8,12,16,12);
        poly({{8,9.5},{5.5,12},{8,14.5}});
        poly({{16,9.5},{18.5,12},{16,14.5}});
    } else if(s=="clarity"){
        auto star=[&](double x,double y,double r) {
            QPainterPath path;
            path.moveTo(x,y-r);
            path.quadTo(x+r*.13,y-r*.13,x+r,y);
            path.quadTo(x+r*.13,y+r*.13,x,y+r);
            path.quadTo(x-r*.13,y+r*.13,x-r,y);
            path.quadTo(x-r*.13,y-r*.13,x,y-r);
            p->drawPath(path);
        };
        star(10,14,7.8);star(18,5.7,3.5);
    } else if(s=="settings"){
        circle(12,12,3.1);QPainterPath path;
        for(int i=0;i<48;i++){double r=(i%6<=2)?9.7:8, a=i*3.141592653589793/24.;QPointF pt(12+r*cos(a),12+r*sin(a));
            if(i)path.lineTo(pt);else path.moveTo(pt);}
        path.closeSubpath();p->drawPath(path);
    } else if(s=="expand"||s=="shrink"){
        for(int i=0;i<4;i++){
            if(s=="expand")poly({{4,9},{4,4},{9,4}});
            else poly({{3,8},{8,8},{8,3}});
            p->translate(24,0);p->rotate(90);}
    } else if(s=="track") {round(2,4.5,20,15,3);line(5.5,11,8,11);line(11,11,18,11);line(5.5,15,13,15);line(16,15,18,15);}
    else if(s=="back") {poly({{11,5},{4,12},{11,19}});line(4,12,20,12);}
    else if(s=="up"){poly({{5,11},{12,4},{19,11}});line(12,4,12,20);}
    else if(s=="down")poly({{6,9},{12,15},{18,9}});
    else if(s=="chevron")poly({{9,6},{15,12},{9,18}});
    else if(s=="check")poly({{4,12},{10,18},{20,6}});
    else if(s=="plus"){line(5,12,19,12);line(12,5,12,19);}
    else if(s=="close"){line(6,6,18,18);line(18,6,6,18);}
    else if(s=="search"){circle(10.5,10.5,6.7);line(15.5,15.5,20.5,20.5);}
    else if(s=="sort"){line(4,6,14,6);line(4,11,11,11);line(4,16,8,16);line(17,5,17,19);poly({{13,15},{17,19},{21,15}});}
    else if(s=="reverse"){line(12,3,12,21);poly({{7,16},{12,21},{17,16}});}
    else if(s=="shuffle"){poly({{3,6},{7,6},{16,18},{21,18},{18,15}});line(21,18,18,21);
        poly({{3,18},{7,18},{9.2,15}});poly({{14,9},{16,6},{21,6},{18,3}});line(21,6,18,9);}
    else if(s=="repeat"||s=="single"){
        poly({{3,11},{3,8},{5,6},{20,6},{17,3}});line(20,6,17,9);
        poly({{21,13},{21,16},{19,18},{4,18},{7,15}});line(4,18,7,21);
        if(s=="single")poly({{10,11},{12,9.5},{12,14.5}});
    } else if(s=="refresh"){p->drawArc(QRectF(4,4,16,16),72*16,286*16);poly({{20,4},{20,10},{14,10}});}
    else if(s=="clear"){poly({{5,6},{6.5,20},{17.5,20},{19,6}});line(3,6,21,6);line(9,3,15,3);line(10,10,10,16);line(14,10,14,16);}
    else if(s=="keys"){round(2,5,20,14,2);for(int i:{6,10,14,18}){line(i,9,i,9.2);line(i,12,i,12.2);}line(8,15.5,16,15.5);}
    else if(s=="locate"){circle(12,12,7);for(int i=0;i<4;i++){line(12,2,12,6);p->translate(24,0);p->rotate(90);}fill();circle(12,12,2.4);}
    else if(s=="film"){round(2,5,20,14,3);poly({{10,9},{15,12},{10,15},{10,9}});}
}
