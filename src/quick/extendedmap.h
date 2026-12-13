#pragma once

#include "maptransform.h"
#include "xyztilesource.h"
#include "rastertilelayer.h"
#include <QQuickItem>

namespace qem {

class ExtendedMap : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(XyzTileSource::Projection projection READ mapProjection WRITE setProjection
               RESET resetProjection NOTIFY projectionChanged)
    Q_PROPERTY(QString crs READ crs WRITE setCrs NOTIFY crsChanged)
    Q_PROPERTY(double baseResolution READ baseResolution WRITE setBaseResolution NOTIFY baseResolutionChanged)
    Q_PROPERTY(QGeoCoordinate center READ center WRITE setCenter NOTIFY centerChanged)
    Q_PROPERTY(double bearing READ bearing WRITE setBearing NOTIFY bearingChanged)
    Q_PROPERTY(double tilt READ tilt WRITE setTilt NOTIFY tiltChanged)
    Q_PROPERTY(double zoomLevel READ zoomLevel WRITE setZoomLevel NOTIFY zoomLevelChanged)
    Q_PROPERTY(RasterTileLayer *baseLayer READ baseLayer CONSTANT)
    Q_PROPERTY(XyzTileSource* source READ source WRITE setSource NOTIFY sourceChanged)
public:
    explicit ExtendedMap(QQuickItem *parent = nullptr);
    QGeoCoordinate center() const { return camera.center; }
    double bearing() const { return camera.bearing; }
    double tilt() const { return camera.tilt; }
    void setBearing(double value);
    void setTilt(double value);
    double zoomLevel() const { return camera.zoomLevel; }
    RasterTileLayer *baseLayer() const { return base; }
    XyzTileSource *source() const;
    XyzTileSource::Projection mapProjection() const { return model; }
    QString crs() const { return customCrs; }
    void setCrs(const QString &value);
    double baseResolution() const { return resolution; }
    void setBaseResolution(double value);
    void setProjection(XyzTileSource::Projection value);
    void resetProjection();
    void setCenter(QGeoCoordinate value);
    void setZoomLevel(double value);
    void setSource(XyzTileSource *value);
    Q_INVOKABLE QPointF fromCoordinate(QGeoCoordinate geo) const;
    Q_INVOKABLE QGeoCoordinate toCoordinate(QPointF point) const;
    Q_INVOKABLE void pan(double dx, double dy);
    Q_INVOKABLE void zoomAt(QPointF pixel, double level);
signals:
    void viewChanged();
    void projectionChanged();
    void crsChanged();
    void crsError(QString message);
    void baseResolutionChanged();
    void sourceChanged();
    void bearingChanged();
    void tiltChanged();
    void zoomLevelChanged();
    void centerChanged();
    void tileError(QUrl url, QString message);
protected:
    void geometryChange(const QRectF &, const QRectF &) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
private:
    friend class MapShape;
    friend class RasterTileLayer;
    void resetSource();
    MapTransform view() const;
    MapCamera camera{{0, 0}, {}, 2};
    std::shared_ptr<MapProjection> projection;
    QString customCrs;
    double resolution = 156543.03392804097;
    RasterTileLayer *base;
    XyzTileSource::Projection model = XyzTileSource::WebMercator;
    std::optional<XyzTileSource::Projection> explicitProjection;
    QPointF last;
};

} // namespace qem
