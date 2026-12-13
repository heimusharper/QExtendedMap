#include "tilematrix.h"
#include <cmath>

namespace qem {
namespace {
bool valid(const TileMatrix &m)
{
    const double east = m.origin.x() + m.columns * (m.resolutionX * m.tileSize.width());
    const double south = m.origin.y() - m.rows * (m.resolutionY * m.tileSize.height());
    return m.columns > 0 && m.rows > 0 && !m.tileSize.isEmpty()
        && std::isfinite(m.origin.x()) && std::isfinite(m.origin.y())
        && std::isfinite(east) && east > m.origin.x()
        && std::isfinite(south) && south < m.origin.y();
}
}

std::optional<TileIndex> TileMatrix::tileAt(QPointF p) const
{
    if (!valid(*this))
        return {};
    const double x = (p.x() - origin.x()) / (resolutionX * tileSize.width());
    const double y = (origin.y() - p.y()) / (resolutionY * tileSize.height());
    if (!(x >= 0 && x < columns && y >= 0 && y < rows))
        return {};
    return TileIndex{qint64(x), qint64(y)};
}

std::optional<QRectF> TileMatrix::bounds(TileIndex index) const
{
    if (!valid(*this) || index.column < 0 || index.column >= columns ||
        index.row < 0 || index.row >= rows)
        return {};
    const double w = resolutionX * tileSize.width();
    const double h = resolutionY * tileSize.height();
    return QRectF(origin.x() + index.column * w, origin.y() - (index.row + 1) * h, w, h);
}

} // namespace qem
