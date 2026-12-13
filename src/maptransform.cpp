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
        !(camera.tilt >= 0 && camera.tilt <= 60) ||
        !std::isfinite(camera.bearing) || camera.viewport.isEmpty() ||
        !std::isfinite(midpoint.x()) || !std::isfinite(midpoint.y()))
        throw std::invalid_argument("Invalid map camera, projection or resolution");
    origin = *center;
    const double angle = std::remainder(camera.bearing, 360.0) * std::numbers::pi / 180;
    cosine = std::cos(angle);
    sine = std::sin(angle);
    const double pitch = camera.tilt * std::numbers::pi / 180;
    tiltCos = std::cos(pitch);
    // Fixed 45 degree vertical FOV. The horizon stays above the viewport.
    perspective = std::sin(pitch) * std::tan(std::numbers::pi / 8) / midpoint.y();
}

MapTransform MapTransform::topDown() const
{
    auto flat = *this;
    flat.cosine = flat.tiltCos = 1;
    flat.sine = flat.perspective = 0;
    return flat;
}

QPointF MapTransform::projectedToScreen(QPointF point) const
{
    const auto d = (point - origin) / resolution;
    const double x = cosine * d.x() - sine * d.y();
    const double y = -sine * d.x() - cosine * d.y();
    const double depth = 1 - y * perspective;
    if (depth <= 0)
        return {qQNaN(), qQNaN()};
    return midpoint + QPointF(x, tiltCos * y) / depth;
}

QPointF MapTransform::screenToProjected(QPointF pixel) const
{
    const auto offset = pixel - midpoint;
    const double denom = tiltCos + offset.y() * perspective;
    if (denom <= 0)
        return {qQNaN(), qQNaN()};
    const auto d = QPointF(offset.x() * tiltCos, offset.y()) * (resolution / denom);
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
    const auto pixel = projectedToScreen(*point);
    if (!std::isfinite(pixel.x()) || !std::isfinite(pixel.y()))
        return {};
    return pixel;
}

QGeoCoordinate MapTransform::toCoordinate(QPointF pixel) const
{
    return projection->inverse(screenToProjected(pixel));
}

} // namespace qem
