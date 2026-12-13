#pragma once

#include <QRectF>
#include <QSize>
#include <optional>

namespace qem {

struct TileIndex {
    qint64 column, row;
    bool operator==(const TileIndex &) const = default;
};

// One level. Origin is the north-west corner, rows increase southwards.
struct TileMatrix {
    QPointF origin;
    qint64 columns, rows;
    QSize tileSize;
    double resolutionX, resolutionY;

    std::optional<TileIndex> tileAt(QPointF projected) const;
    std::optional<QRectF> bounds(TileIndex index) const;
};

} // namespace qem
