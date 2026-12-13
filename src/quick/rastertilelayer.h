#pragma once

#include "xyztilesource.h"
#include <QQuickItem>
#include <atomic>
#include <memory>

namespace qem {

class TileLoader;
struct WarpInput;
struct WarpPlan;

class RasterTileLayer : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int tileCount READ tileCount NOTIFY statisticsChanged)
    Q_PROPERTY(double warpMs READ warpMs NOTIFY statisticsChanged)
    Q_PROPERTY(XyzTileSource *source READ source WRITE setSource NOTIFY sourceChanged)
public:
    explicit RasterTileLayer(QQuickItem *parent = nullptr);
    ~RasterTileLayer() override;
    XyzTileSource *source() const { return tiles; }
    int tileCount() const { return count; }
    double warpMs() const { return elapsed; }
    void setSource(XyzTileSource *value);
signals:
    void statisticsChanged();
    void sourceChanged();
    void tileError(QUrl url, QString message);
protected:
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *, UpdatePaintNodeData *) override;
private:
    int count = 0;
    double elapsed = 0;
    void statistics(int tiles, double ms);
    void resetSource();
    void warp(const WarpInput &input);
    std::shared_ptr<std::atomic_bool> cancelled;
    QImage frame;
    std::shared_ptr<WarpPlan> mesh;
    QHash<QString, QImage> meshImages;
    QPolygonF footprint;
    QTransform preview;
    void rememberView();
    QString frameCrs;
    XyzTileSource::Projection frameModel = XyzTileSource::WebMercator;
    void attach(QQuickItem *parent);
    QMetaObject::Connection viewConnection;
    XyzTileSource *tiles = nullptr;
    TileLoader *loader = nullptr;
    struct Placement {
        QString key;
        QRectF rect;
        double v0, v1;
    };
    QList<Placement> placements;
};

} // namespace qem
