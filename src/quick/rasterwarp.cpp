#include "rasterwarp.h"
#include "projprojection.h"
#include <cmath>

namespace qem {
namespace {
std::shared_ptr<MapProjection> makeProjection(const QString &name, Mercator::Model model)
{
    if (name.isEmpty())
        return std::make_shared<Mercator>(model);
    auto crs = std::make_shared<ProjProjection>(name);
    return crs->isValid() ? crs : nullptr;
}
}

// Inverse sampling gives coverage even for curved tile edges and avoids guessing
// which source tiles intersect a viewport around a projection discontinuity.
WarpPlan WarpPlan::build(const WarpInput &in, const std::atomic_bool &cancelled)
{
    if (cancelled)
        return {};
    WarpPlan plan;
    auto target = makeProjection(in.targetCrs, in.targetModel);
    auto source = makeProjection(in.sourceCrs, in.sourceModel);
    if (!target || !source || !target->forward(in.camera.center)) {
        plan.error = QStringLiteral("Invalid source or target CRS");
        return plan;
    }
    const MapTransform view(target, in.camera, in.baseResolution);
    plan.size = in.camera.viewport.toSize();
    const auto &grid = in.grid;
    const double w = grid.tileSize.width() * grid.resolutionX;
    const double h = grid.tileSize.height() * grid.resolutionY;
    QHash<quint64, int> indices;
    plan.samples.resize(qsizetype(plan.size.width()) * plan.size.height());
    auto *sample = plan.samples.data();
    for (int j = 0; j < plan.size.height(); ++j) {
        if (cancelled)
            return {};
        for (int i = 0; i < plan.size.width(); ++i, ++sample) {
            const auto point = source->forward(view.toCoordinate({i + .5, j + .5}));
            if (!point)
                continue;
            const auto index = grid.tileAt(*point);
            if (!index)
                continue;
            const int x = int(index->column), y = int(index->row);
            const quint64 key = (quint64(x) << 32) | quint32(y);
            auto it = indices.find(key);
            if (it == indices.end()) {
                if (indices.size() >= 512) {
                    plan.error = QStringLiteral("Too many tiles for this resolution; adjust matrix levels");
                    return plan;
                }
                it = indices.insert(key, int(plan.requests.size()));
                plan.requests.append({QStringLiteral("%1/%2/%3").arg(in.zoom).arg(x).arg(y),
                                      in.zoom, x, y});
            }
            *sample = {it.value(), float((point->x() - grid.origin.x()) / w - x),
                       float((grid.origin.y() - point->y()) / h - y)};
        }
    }
    return plan;
}

QImage WarpPlan::render(const QHash<QString, QImage> &images) const
{
    QList<QImage> tiles;
    for (const auto &req : requests)
        tiles.append(images.value(req.key).convertToFormat(QImage::Format_ARGB32_Premultiplied));
    QImage result(size, QImage::Format_ARGB32_Premultiplied);
    if (result.isNull())
        return {};
    result.fill(Qt::transparent);
    auto *sample = samples.constData();
    for (int y = 0; y < size.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < size.width(); ++x, ++sample) {
            if (sample->tile < 0)
                continue;
            const auto &tile = tiles.at(sample->tile);
            if (!tile.isNull()) {
                const int u = qBound(0, int(sample->u * tile.width()), tile.width()-1);
                const int v = qBound(0, int(sample->v * tile.height()), tile.height()-1);
                line[x] = reinterpret_cast<const QRgb *>(tile.constScanLine(v))[u];
            }
        }
    }
    return result;
}
} // namespace qem
