#include "maptransform.h"
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace qem {

MapTransform::MapTransform(std::shared_ptr<const MapProjection> crs,
                           const MapCamera &camera, double baseResolution)
    : projection(std::move(crs)),
      midpoint(camera.viewport.width() / 2, camera.viewport.height() / 2),
      resolution(baseResolution * std::exp2(-camera.zoomLevel))
{
    const auto center = projection ? projection->forward(camera.center) : std::nullopt;
    if (!center || !std::isfinite(resolution) || resolution <= 0 ||
        !std::isfinite(camera.bearing) || camera.viewport.isEmpty() ||
        !std::isfinite(midpoint.x()) || !std::isfinite(midpoint.y()))
        throw std::invalid_argument("Invalid map camera, projection or resolution");
    origin = *center;
    const double angle = std::remainder(camera.bearing, 360.0) * std::numbers::pi / 180;
    cosine = std::cos(angle);
    sine = std::sin(angle);
}

QPointF MapTransform::projectedToScreen(QPointF point) const
{
    const auto d = point - origin;
    return midpoint + QPointF(cosine * d.x() - sine * d.y(),
                             -sine * d.x() - cosine * d.y()) / resolution;
}

QPointF MapTransform::screenToProjected(QPointF pixel) const
{
    const auto d = (pixel - midpoint) * resolution;
    return origin + QPointF(cosine * d.x() - sine * d.y(),
                           -sine * d.x() - cosine * d.y());
}

std::optional<QPointF> MapTransform::fromCoordinate(const QGeoCoordinate &geo) const
{
    auto point = projection->forward(geo);
    if (!point)
        return {};
    // Pick the nearest world copy for markers. Raw tile geometry stays unwrapped.
    if (auto period = projection->horizontalPeriod())
        point->setX(origin.x() + std::remainder(point->x() - origin.x(), *period));
    return projectedToScreen(*point);
}

QGeoCoordinate MapTransform::toCoordinate(QPointF pixel) const
{
    return projection->inverse(screenToProjected(pixel));
}

} // namespace qem
