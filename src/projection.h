#pragma once

#include <QGeoCoordinate>
#include <QPointF>
#include <optional>

namespace qem {

// Projected axes point east and north. A missing result means outside the domain.
class MapProjection {
public:
    virtual ~MapProjection() = default;
    virtual std::optional<QPointF> forward(const QGeoCoordinate &) const = 0;
    virtual QGeoCoordinate inverse(QPointF) const = 0;
    virtual std::optional<double> horizontalPeriod() const { return {}; }
};

class Mercator final : public MapProjection {
public:
    enum class Model { Web, Ellipsoidal };
    explicit Mercator(Model model);
    std::optional<QPointF> forward(const QGeoCoordinate &) const override;
    QGeoCoordinate inverse(QPointF) const override;
    std::optional<double> horizontalPeriod() const override;

private:
    double eccentricity;
};

} // namespace qem
