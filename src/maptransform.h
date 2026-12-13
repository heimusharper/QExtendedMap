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
};

class MapTransform {
public:
    // Throws std::invalid_argument for unusable camera or scale.
    MapTransform(std::shared_ptr<const MapProjection> projection,
                 const MapCamera &camera, double unitsPerPixelAtZoomZero);
    QPointF projectedToScreen(QPointF point) const;
    QPointF screenToProjected(QPointF pixel) const;
    std::optional<QPointF> fromCoordinate(const QGeoCoordinate &geo) const;
    QGeoCoordinate toCoordinate(QPointF pixel) const;

private:
    std::shared_ptr<const MapProjection> projection;
    QPointF origin, midpoint;
    double resolution, cosine, sine;
};

} // namespace qem
