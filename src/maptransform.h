#pragma once

#include "projection.h"
#include <QSizeF>
#include <memory>

namespace qem {

struct MapCamera {
    QGeoCoordinate center;
    QSizeF viewport;
    double zoomLevel = 0;
    double bearing = 0; // clockwise degrees from north
    double tilt = 0; // degrees from nadir, 0 to 60
};

class MapTransform {
public:
    // Throws std::invalid_argument for unusable camera or scale.
    MapTransform(std::shared_ptr<const MapProjection> projection,
                 const MapCamera &camera, double unitsPerPixelAtZoomZero);
    // Height above the viewport available before reaching the horizon.
    double horizonMargin() const { return perspective > 0 ? tiltCos / perspective - midpoint.y() : qInf(); }
    MapTransform topDown() const;
    QPointF projectedToScreen(QPointF point) const;
    QPointF screenToProjected(QPointF pixel) const;
    std::optional<QPointF> fromCoordinate(const QGeoCoordinate &geo) const;
    QGeoCoordinate toCoordinate(QPointF pixel) const;

private:
    std::shared_ptr<const MapProjection> projection;
    QPointF origin, midpoint;
    double resolution, cosine, sine, tiltCos, perspective;
};

} // namespace qem
