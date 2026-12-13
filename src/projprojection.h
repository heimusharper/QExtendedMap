#pragma once
#include "projection.h"
#include <memory>

namespace qem {

// Each instance is confined to the thread that created its PROJ context.
class ProjProjection final : public MapProjection {
public:
#ifdef QEM_PROJ
    static constexpr bool available = true;
#else
    static constexpr bool available = false;
#endif
    explicit ProjProjection(const QString &crs);
    ~ProjProjection() override;
    bool isValid() const;
    std::optional<QPointF> forward(const QGeoCoordinate &) const override;
    QGeoCoordinate inverse(QPointF) const override;
private:
    struct State;
    std::unique_ptr<State> state;
};

} // namespace qem
