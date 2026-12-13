#include "rasterwarp.h"
#include "projprojection.h"
#include <QVarLengthArray>
#include <algorithm>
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

struct Point {
    QPointF screen, uv; // continuous source tile coordinates before clipping
    bool valid() const { return std::isfinite(uv.x()) && std::isfinite(uv.y()); }
};
using Polygon = QVarLengthArray<Point, 8>;

// Sutherland-Hodgman in tile space, interpolating screen positions on the edges.
Polygon clip(const Polygon &poly, bool horizontal, double boundary, int sign)
{
    Polygon result;
    if (poly.isEmpty())
        return result;
    auto distance = [&](const Point &p) {
        return sign * ((horizontal ? p.uv.x() : p.uv.y()) - boundary);
    };
    auto a = poly.back();
    double da = distance(a);
    for (const auto &b : poly) {
        const double db = distance(b);
        if ((da < 0) != (db < 0)) {
            const double t = da / (da - db);
            result.append({a.screen + (b.screen - a.screen) * t, a.uv + (b.uv - a.uv) * t});
        }
        if (db >= 0)
            result.append(b);
        a = b;
        da = db;
    }
    return result;
}

class Mesh {
public:
    const WarpInput &in;
    const MapTransform &view;
    const MapProjection &target, &source;
    const std::atomic_bool &cancelled;
    WarpPlan plan;
    QHash<quint64, int> indices;

    Point sample(QPointF screen) const
    {
        const auto &g = in.grid;
        const auto projected = view.screenToProjected(screen);
        auto point = projected;
        if (in.targetCrs != in.sourceCrs || (in.targetCrs.isEmpty() && in.targetModel != in.sourceModel)) {
            const auto mapped = source.forward(target.inverse(projected));
            if (!mapped)
                return {screen, {qQNaN(), qQNaN()}};
            point = *mapped;
            // Both built-in projections have identical eastings. Keep all world copies.
            if (in.wrapX && in.targetCrs.isEmpty())
                point.setX(projected.x());
        }
        if (in.projectedToPixel) {
            const auto pixel = in.projectedToPixel->map(point);
            return {screen, {pixel.x()/g.tileSize.width(), pixel.y()/g.tileSize.height()}};
        }
        return {screen, {(point.x() - g.origin.x()) / (g.tileSize.width() * g.resolutionX),
                         (g.origin.y() - point.y()) / (g.tileSize.height() * g.resolutionY)}};
    }

    void triangle(Point a, Point b, Point c)
    {
        const double cols = in.grid.columns, rows = in.grid.rows;
        const double x0 = std::min({a.uv.x(), b.uv.x(), c.uv.x()});
        const double x1 = std::max({a.uv.x(), b.uv.x(), c.uv.x()});
        const double y0 = std::max(0., std::min({a.uv.y(), b.uv.y(), c.uv.y()}));
        const double y1 = std::min(rows, std::max({a.uv.y(), b.uv.y(), c.uv.y()}));
        if (y0 > y1 || y0 >= rows || (!in.wrapX && (x1 < 0 || x0 >= cols)))
            return;
        if (x1 - x0 > 512 || y1 - y0 > 512)
            return;
        Polygon original{a, b, c};
        // A subpixel cell at a discontinuity can have one constant sample.
        const int col0 = int(std::floor(x0)), row0 = int(std::floor(y0));
        const int colEnd = qMax(col0 + 1, int(std::ceil(x1)));
        const int rowEnd = qMax(row0 + 1, int(std::ceil(y1)));
        for (int col = col0; col < colEnd; ++col) {
            if (!in.wrapX && (col < 0 || col >= cols))
                continue;
            const auto strip = clip(clip(original, true, col, 1), true, col + 1, -1);
            const int x = (col % int(cols) + int(cols)) % int(cols);
            for (int y = row0; y < rowEnd; ++y) {
                const auto polygon = clip(clip(strip, false, y, 1), false, y + 1, -1);
                if (polygon.size() < 3)
                    continue;
                const quint64 key = (quint64(x) << 32) | quint32(y);
                auto it = indices.find(key);
                if (it == indices.end()) {
                    if (indices.size() >= 512) {
                        plan.error = QStringLiteral("Too many tiles for this resolution; adjust matrix levels");
                        return;
                    }
                    it = indices.insert(key, int(plan.requests.size()));
                    plan.requests.append({QStringLiteral("%1/%2/%3").arg(in.zoom).arg(x).arg(y),
                                          in.zoom, x, y});
                    plan.triangles.emplaceBack();
                }
                auto &vertices = plan.triangles[it.value()];
                auto append = [&](const Point &p) {
                    vertices.append({float(p.screen.x()), float(p.screen.y()),
                                     float(p.uv.x() - col), float(p.uv.y() - y)});
                };
                for (int i = 2; i < polygon.size(); ++i) {
                    append(polygon[0]);
                    append(polygon[i-1]);
                    append(polygon[i]);
                }
            }
        }
    }

    void cell(Point a, Point b, Point c, Point d, int depth)
    {
        if (cancelled || !plan.error.isEmpty())
            return;
        const auto mid = sample((a.screen + c.screen) / 2);
        const auto ab = sample((a.screen + b.screen) / 2);
        const auto bc = sample((b.screen + c.screen) / 2);
        const auto cd = sample((c.screen + d.screen) / 2);
        const auto da = sample((d.screen + a.screen) / 2);
        const auto error = [&](Point p, Point q, Point actual) {
            if (!p.valid() || !q.valid() || !actual.valid())
                return true;
            const auto diff = (p.uv + q.uv) / 2 - actual.uv;
            return std::abs(diff.x()) * in.grid.tileSize.width() > .2
                || std::abs(diff.y()) * in.grid.tileSize.height() > .2;
        };
        const double span = std::max(c.screen.x()-a.screen.x(), c.screen.y()-a.screen.y());
        if (!mid.valid() && !a.valid() && !b.valid() && !c.valid() && !d.valid() &&
            !ab.valid() && !bc.valid() && !cd.valid() && !da.valid() && span <= 32)
            return;
        const bool subdivide = span > 96 || error(a,c,mid) || error(a,b,ab) ||
                               error(b,c,bc) || error(c,d,cd) || error(d,a,da);
        if (subdivide && span > 1 && depth < 16) {
            cell(a, ab, mid, da, depth+1);
            cell(ab, b, bc, mid, depth+1);
            cell(mid, bc, c, cd, depth+1);
            cell(da, mid, cd, d, depth+1);
        } else if (subdivide) {
            // Do not interpolate across a projection singularity or a longitude seam.
            if (!mid.valid())
                return;
            const auto &g = in.grid;
            const double x = std::floor(mid.uv.x()), y = std::floor(mid.uv.y());
            if (y < 0 || y >= g.rows || (!in.wrapX && (x < 0 || x >= g.columns)))
                return;
            a.uv = b.uv = c.uv = d.uv = mid.uv;
            triangle(a,b,c);
            triangle(a,c,d);
        } else {
            triangle(a,b,c);
            triangle(a,c,d);
        }
    }
};
}

WarpPlan WarpPlan::build(const WarpInput &in, const std::atomic_bool &cancelled)
{
    if (cancelled)
        return {};
    auto target = makeProjection(in.targetCrs, in.targetModel);
    auto source = makeProjection(in.sourceCrs, in.sourceModel);
    if (!target || !source || !target->forward(in.camera.center)) {
        WarpPlan failed;
        failed.error = QStringLiteral("Invalid source or target CRS");
        return failed;
    }
    const MapTransform view(target, in.camera, in.baseResolution);
    Mesh mesh{in, view, *target, *source, cancelled, {}, {}};
    mesh.plan.size = in.camera.viewport.toSize();
    const double w = in.camera.viewport.width(), h = in.camera.viewport.height();
    const int dx = in.buffer.width(), dy = in.buffer.height();
    // Stay clear of the singularity at the horizon, even on small tilted maps.
    const int top = int(std::min(double(dy), view.horizonMargin() * .5));
    mesh.plan.renderRect = QRect(QPoint(), mesh.plan.size).adjusted(-dx, -top, dx, dy);
    const auto patch = [&](double l, double t, double r, double b) {
        if (l < r && t < b && !cancelled && mesh.plan.error.isEmpty())
            mesh.cell(mesh.sample({l,t}), mesh.sample({r,t}), mesh.sample({r,b}), mesh.sample({l,b}), 0);
    };
    // Requests follow insertion order. Finish the viewport before its margins.
    patch(0, 0, w, h);
    mesh.plan.visibleCount = int(mesh.plan.requests.size());
    const bool visibleOk = mesh.plan.error.isEmpty();
    patch(-dx, -top, w+dx, 0);
    patch(-dx, h, w+dx, h+dy);
    patch(-dx, 0, 0, h);
    patch(w, 0, w+dx, h);
    if (visibleOk && !mesh.plan.error.isEmpty() && !cancelled) {
        // A very dense matrix may fit the viewport but exceed the tile budget with margins.
        auto reduced = in;
        reduced.buffer = {0, 0};
        return build(reduced, cancelled);
    }
    return std::move(mesh.plan);
}

// Software Qt Quick cannot draw custom QSGGeometry. Rasterize the same triangles
// at pixel centers without running a CRS transformation for every pixel.
QImage WarpPlan::render(const QHash<QString, QImage> &images) const
{
    QImage result(renderRect.size(), QImage::Format_ARGB32_Premultiplied);
    if (result.isNull())
        return {};
    result.setOffset(renderRect.topLeft());
    result.fill(Qt::transparent);
    for (int i = 0; i < requests.size(); ++i) {
        const auto tile = images.value(requests[i].key).convertToFormat(result.format());
        if (tile.isNull())
            continue;
        const auto &v = triangles[i];
        for (int j = 0; j < v.size(); j += 3) {
            const auto &a = v[j], &b = v[j+1], &c = v[j+2];
            const double bx = b.x-a.x, by = b.y-a.y, cx = c.x-a.x, cy = c.y-a.y;
            const double det = bx*cy - by*cx;
            if (std::abs(det) < 1e-10)
                continue;
            const int x0 = qFloor(std::min({a.x,b.x,c.x})), y0 = qFloor(std::min({a.y,b.y,c.y}));
            const int x1 = qMin(renderRect.right()+1, qCeil(std::max({a.x,b.x,c.x})));
            const int y1 = qMin(renderRect.bottom()+1, qCeil(std::max({a.y,b.y,c.y})));
            for (int y = qMax(renderRect.top(),y0); y < y1; ++y) {
                auto *line = reinterpret_cast<QRgb *>(result.scanLine(y - renderRect.top()));
                for (int x = qMax(renderRect.left(),x0); x < x1; ++x) {
                    const double dx = x+.5-a.x, dy = y+.5-a.y;
                    const double s = (dx*cy-dy*cx)/det, t = (dy*bx-dx*by)/det;
                    if (s < -1e-6 || t < -1e-6 || s+t > 1.000001)
                        continue;
                    const double u = a.u + s*(b.u-a.u) + t*(c.u-a.u);
                    const double v0 = a.v + s*(b.v-a.v) + t*(c.v-a.v);
                    const int tx = qBound(0, int(u * tile.width()), tile.width()-1);
                    const int ty = qBound(0, int(v0 * tile.height()), tile.height()-1);
                    line[x - renderRect.left()] = reinterpret_cast<const QRgb *>(tile.constScanLine(ty))[tx];
                }
            }
        }
    }
    return result;
}
} // namespace qem
