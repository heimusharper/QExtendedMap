#include "projprojection.h"
#include <cmath>
#ifdef QEM_PROJ
#include <proj.h>
#endif

namespace qem {
struct ProjProjection::State {
#ifdef QEM_PROJ
    PJ_CONTEXT *ctx = proj_context_create();
    PJ *operation = nullptr;
    ~State() {
        proj_destroy(operation);
        proj_context_destroy(ctx);
    }
#endif
};

ProjProjection::ProjProjection(const QString &crs) : state(std::make_unique<State>())
{
#ifdef QEM_PROJ
    if (!state->ctx)
        return;
#ifdef QEM_PROJ_DATA
    const char *path = QEM_PROJ_DATA;
    proj_context_set_search_paths(state->ctx, 1, &path);
#endif
    proj_log_level(state->ctx, PJ_LOG_NONE);
    auto *op = proj_create_crs_to_crs(state->ctx, "EPSG:4326", crs.toUtf8(), nullptr);
    if (op) {
        state->operation = proj_normalize_for_visualization(state->ctx, op);
        proj_destroy(op);
    }
#else
    Q_UNUSED(crs);
#endif
}

ProjProjection::~ProjProjection() = default;

bool ProjProjection::isValid() const
{
#ifdef QEM_PROJ
    return state->operation != nullptr;
#else
    return false;
#endif
}

std::optional<QPointF> ProjProjection::forward(const QGeoCoordinate &geo) const
{
#ifdef QEM_PROJ
    if (isValid() && geo.isValid()) {
        auto p = proj_trans(state->operation, PJ_FWD, proj_coord(geo.longitude(), geo.latitude(), 0, 0));
        if (std::isfinite(p.xy.x) && std::isfinite(p.xy.y))
            return QPointF(p.xy.x, p.xy.y);
    }
#else
    Q_UNUSED(geo);
#endif
    return {};
}

QGeoCoordinate ProjProjection::inverse(QPointF point) const
{
#ifdef QEM_PROJ
    if (isValid()) {
        auto p = proj_trans(state->operation, PJ_INV, proj_coord(point.x(), point.y(), 0, 0));
        if (std::isfinite(p.xy.x) && std::isfinite(p.xy.y))
            return {p.xy.y, std::remainder(p.xy.x, 360.)};
    }
#else
    Q_UNUSED(point);
#endif
    return {};
}
} // namespace qem
