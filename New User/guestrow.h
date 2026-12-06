#pragma once
#include <QtGui/QPaintEngine>
#include <QtGui/QPainterPath>

// Forward the host delegate's drawing at its own coordinates. Only text ink and
// the leading status image change; the host retains layout, shaping and elision.
class GuestRowEngine final : public QPaintEngine {
    QPainter& out;
    const QRect row;
    const QColor ink;
    const QString symbol;
    bool replaced=false;
    bool drewText=false;

    template<class F> void draw(F operation){
        auto* source=painter();
        out.save();
        out.setWorldTransform(source->worldTransform(),true);
        if(source->hasClipping())out.setClipPath(source->clipPath(),Qt::IntersectClip);
        out.setPen(source->pen());out.setBrush(source->brush());
        out.setBrushOrigin(source->brushOrigin());out.setFont(source->font());
        out.setOpacity(source->opacity());
        out.setRenderHints(source->renderHints());
        out.setCompositionMode(source->compositionMode());
        operation();
        out.restore();
    }
    bool warningAt(const QRectF& box){
        const auto mapped=painter()->worldTransform().mapRect(box);
        if(replaced || drewText || symbol.isEmpty() || mapped.left()<row.left()-1 ||
           mapped.left()>row.left()+row.height() || mapped.width()>row.height()+4 ||
           mapped.width()<6 || mapped.height()<6)return false;
        replaced=true;
        auto font=QFont("Segoe UI Emoji");
        font.setPixelSize(qMax(1,int(box.height())));
        out.setFont(font);out.setPen(QColor("#ffcf40"));
        out.drawText(box,Qt::AlignCenter,symbol);
        return true;
    }
public:
    GuestRowEngine(QPainter& target,QRect bounds,QColor color,QString emoji)
        :QPaintEngine(AllFeatures),out(target),row(bounds),ink(color),symbol(emoji){}
    Type type() const override{return User;}
    bool begin(QPaintDevice*) override{return true;}
    bool end() override{return true;}
    void updateState(const QPaintEngineState&) override{}
    void drawTextItem(const QPointF& point,const QTextItem& item) override{
        drewText=true;
        draw([&]{out.setPen(ink);out.drawTextItem(point,item);});
    }
    void drawPixmap(const QRectF& box,const QPixmap& pm,const QRectF& source) override{
        draw([&]{if(!warningAt(box))out.drawPixmap(box,pm,source);});
    }
    void drawImage(const QRectF& box,const QImage& im,const QRectF& source,Qt::ImageConversionFlags flags) override{
        draw([&]{if(!warningAt(box))out.drawImage(box,im,source,flags);});
    }
    void drawTiledPixmap(const QRectF& r,const QPixmap& pm,const QPointF& offset) override{
        draw([&]{out.drawTiledPixmap(r,pm,offset);});
    }
    void drawPath(const QPainterPath& path) override{draw([&]{out.drawPath(path);});}
    void drawRects(const QRectF* r,int n) override{draw([&]{out.drawRects(r,n);});}
    void drawRects(const QRect* r,int n) override{draw([&]{out.drawRects(r,n);});}
    void drawLines(const QLineF* l,int n) override{draw([&]{out.drawLines(l,n);});}
    void drawLines(const QLine* l,int n) override{draw([&]{out.drawLines(l,n);});}
    void drawEllipse(const QRectF& r) override{draw([&]{out.drawEllipse(r);});}
    void drawEllipse(const QRect& r) override{draw([&]{out.drawEllipse(r);});}
    void drawPoints(const QPointF* p,int n) override{draw([&]{out.drawPoints(p,n);});}
    void drawPoints(const QPoint* p,int n) override{draw([&]{out.drawPoints(p,n);});}
    void drawPolygon(const QPointF* p,int n,PolygonDrawMode mode) override{
        draw([&]{
            if(mode==PolylineMode)out.drawPolyline(p,n);
            else out.drawPolygon(p,n,mode==OddEvenMode?Qt::OddEvenFill:Qt::WindingFill);
        });
    }
};

class GuestRowDevice final : public QPaintDevice {
    QPaintDevice* target;
    mutable GuestRowEngine engine;
public:
    GuestRowDevice(QPainter& p,QRect row,QColor color,QString emoji)
        :target(p.device()),engine(p,row,color,emoji){}
    QPaintEngine* paintEngine() const override{return &engine;}
protected:
    int metric(PaintDeviceMetric m) const override{
        switch(m){
        case PdmWidth:return target->width();
        case PdmHeight:return target->height();
        case PdmWidthMM:return target->widthMM();
        case PdmHeightMM:return target->heightMM();
        case PdmDepth:return target->depth();
        case PdmNumColors:return target->colorCount();
        case PdmDpiX:return target->logicalDpiX();
        case PdmDpiY:return target->logicalDpiY();
        case PdmPhysicalDpiX:return target->physicalDpiX();
        case PdmPhysicalDpiY:return target->physicalDpiY();
        case PdmDevicePixelRatio:return target->devicePixelRatio();
        case PdmDevicePixelRatioScaled:return qRound(target->devicePixelRatioF()*devicePixelRatioFScale());
        }
        return 0;
    }
};
