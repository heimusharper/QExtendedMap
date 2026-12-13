#pragma once
#include "maptransform.h"
#include "tilematrix.h"
#include <QImage>
#include <QTransform>
#include <QHash>
#include <atomic>

namespace qem {

struct Request {
    QString key;
    int z, x, y;
};

struct WarpInput {
    MapCamera camera;
    QString targetCrs, sourceCrs;
    Mercator::Model targetModel, sourceModel;
    double baseResolution;
    int zoom;
    TileMatrix grid;
    bool wrapX = false;
    QSize buffer{0, 0};
    std::optional<QTransform> projectedToPixel = std::nullopt;
};

struct WarpPlan {
    struct Vertex { float x, y, u, v; };
    QSize size; // Original viewport, independent of the buffered image.
    QRect renderRect;
    QString error;
    int visibleCount = 0;
    QList<Request> requests;
    QList<QList<Vertex>> triangles; // parallel to requests, three vertices per triangle
    static WarpPlan build(const WarpInput &input, const std::atomic_bool &cancelled);
    QImage render(const QHash<QString, QImage> &images) const;
};
} // namespace qem
