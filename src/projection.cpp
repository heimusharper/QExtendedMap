#include "projection.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace qem {
namespace {
constexpr double radius = 6378137.0;
constexpr double flattening = 1.0 / 298.257223563;
constexpr double radians = std::numbers::pi / 180;
}

Mercator::Mercator(Model model)
    : eccentricity(model == Model::Web ? 0 : std::sqrt(flattening * (2 - flattening)))
{}

std::optional<double> Mercator::horizontalPeriod() const
{
    return 2 * std::numbers::pi * radius;
}

std::optional<QPointF> Mercator::forward(const QGeoCoordinate &geo) const
{
    if (!geo.isValid() || std::abs(geo.latitude()) >= 90)
        return {};
    const double phi = geo.latitude() * radians;
    const double psi = std::asinh(std::tan(phi))
                     - eccentricity * std::atanh(eccentricity * std::sin(phi));
    return QPointF(radius * (geo.longitude() * radians), radius * psi);
}

QGeoCoordinate Mercator::inverse(QPointF p) const
{
    if (!std::isfinite(p.x()) || !std::isfinite(p.y()))
        return {};
    const double psi = p.y() / radius;
    double phi = std::atan(std::sinh(psi));
    // Fixed-point iteration starting with the spherical inverse.
    if (eccentricity != 0) {
        for (int i = 0; i < 12; ++i) {
            const double correction = eccentricity * std::atanh(eccentricity * std::sin(phi));
            const double next = std::atan(std::sinh(psi + correction));
            const double change = std::abs(next - phi);
            phi = next;
            if (change < 1e-14)
                break;
        }
    }
    const double lon = std::remainder(p.x(), *horizontalPeriod()) / radius / radians;
    if (std::abs(phi / radians) >= 90)
        return {};
    return {phi / radians, std::clamp(lon, -180.0, 180.0)};
}

} // namespace qem
