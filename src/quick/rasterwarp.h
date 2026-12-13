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
};

struct WarpPlan {
    struct Sample { int tile = -1; float u = 0, v = 0; };
    QSize size;
    QString error;
    QList<Request> requests;
    QList<Sample> samples;
    static WarpPlan build(const WarpInput &input, const std::atomic_bool &cancelled);
    QImage render(const QHash<QString, QImage> &images) const;
};
} // namespace qem
