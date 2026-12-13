#pragma once

#include "maptransform.h"
#include "xyztilesource.h"
#include <QQuickItem>

namespace qem {

class TileLoader;

class ExtendedMap : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QGeoCoordinate center READ center WRITE setCenter NOTIFY centerChanged)
    Q_PROPERTY(double zoomLevel READ zoomLevel WRITE setZoomLevel NOTIFY zoomLevelChanged)
    Q_PROPERTY(XyzTileSource* source READ source WRITE setSource NOTIFY sourceChanged)
public:
    explicit ExtendedMap(QQuickItem *parent = nullptr);
    QGeoCoordinate center() const { return camera.center; }
    double zoomLevel() const { return camera.zoomLevel; }
    XyzTileSource *source() const { return tiles; }
    void setCenter(QGeoCoordinate value);
    void setZoomLevel(double value);
    void setSource(XyzTileSource *value);
    Q_INVOKABLE QPointF fromCoordinate(QGeoCoordinate geo) const;
    Q_INVOKABLE QGeoCoordinate toCoordinate(QPointF point) const;
    Q_INVOKABLE void pan(double dx, double dy);
    Q_INVOKABLE void zoomAt(QPointF pixel, double level);
signals:
    void viewChanged();
    void sourceChanged();
    void zoomLevelChanged();
    void centerChanged();
    void tileError(QUrl url, QString message);
protected:
    void geometryChange(const QRectF &, const QRectF &) override;
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *, UpdatePaintNodeData *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
private:
    friend class MapShape;
    void resetSource();
    MapTransform view() const;
    MapCamera camera{{0, 0}, {}, 2};
    std::shared_ptr<Mercator> projection;
    XyzTileSource *tiles = nullptr;
    TileLoader *loader = nullptr;
    QPointF last;
    struct Placement { QString key; QRectF rect; };
    QList<Placement> visible;
};

} // namespace qem
