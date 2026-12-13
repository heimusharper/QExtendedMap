#pragma once
#include "maptransform.h"
#include "tilematrix.h"
#include <QImage>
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
};

struct WarpPlan {
    struct Vertex { float x, y, u, v; };
    QSize size;
    QString error;
    QList<Request> requests;
    QList<QList<Vertex>> triangles; // parallel to requests, three vertices per triangle
    static WarpPlan build(const WarpInput &input, const std::atomic_bool &cancelled);
    QImage render(const QHash<QString, QImage> &images) const;
};
} // namespace qem
