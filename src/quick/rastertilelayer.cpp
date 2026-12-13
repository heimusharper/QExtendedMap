#include "rastertilelayer.h"
#include "extendedmap.h"
#include "tilematrix.h"
#include "rasterwarp.h"
#include "tilesources.h"
#include "geotiffsource.h"
#include <utility>
#include <QCache>
#include <QTimer>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QNetworkDiskCache>
#include <QStandardPaths>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGTextureMaterial>
#include <QSGRendererInterface>
#include <QtConcurrentRun>
#include <cmath>

namespace qem {

// All opt-in HTTP sources use one disk cache in the GUI thread.
static QNetworkAccessManager *diskNetwork()
{
    auto *manager = qApp->findChild<QNetworkAccessManager *>("qemDiskNetwork", Qt::FindDirectChildrenOnly);
    if (!manager) {
        manager = new QNetworkAccessManager(qApp);
        manager->setObjectName("qemDiskNetwork");
        auto *cache = new QNetworkDiskCache(manager);
        cache->setCacheDirectory(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                                 + "/qem-tiles");
        cache->setMaximumCacheSize(128LL * 1024 * 1024);
        manager->setCache(cache);
    }
    return manager;
}

// One loader per source revision. Destroying it disconnects all stale callbacks.
class TileLoader : public QObject {
public:
    explicit TileLoader(RasterTileLayer *item) : QObject(item), map(item)
    {
        refresh.setSingleShot(true);
        connect(&refresh, &QTimer::timeout, this, [this] {
            if (ready)
                ready();
        });
    }
    QHash<QString, QImage> images;

    QHash<QString, QImage> previews;

    QHash<QString, QImage> snapshot() const
    {
        auto result = previews;
        result.insert(images);
        return result;
    }

    void select(const QList<Request> &requests, std::function<void()> complete = {},
                int visibleCount = 0, std::function<void()> visible = {})
    {
        refresh.stop();
        children.clear();
        ready = std::move(complete);
        viewportReady = std::move(visible);
        missingVisible.clear();
        pending.clear();
        wanted.clear();
        for (const auto &r : requests) {
            if (wanted.contains(r.key))
                continue;
            wanted.insert(r.key);
            if (images.contains(r.key))
                continue;
            if (auto *image = cache.object(r.key)) {
                images.insert(r.key, *image);
                continue;
            }
            if (viewportReady && wanted.size() <= visibleCount)
                missingVisible.insert(r.key);
            const auto *wmts = qobject_cast<WmtsTileSource *>(map->source());
            if (r.z > 0 && map->source()->parentFallback && (!wmts || wmts->matrices.isEmpty()))
                preparePreview(r);
            if (!active.contains(r.key))
                pending.append(r);
        }
        previews.removeIf([this](auto it) { return !wanted.contains(it.key()); });
        images.removeIf([this](auto it) { return !wanted.contains(it.key()) && !children.contains(it.key()); });
        pump();
    }

private:
    std::function<void()> ready, viewportReady;
    QSet<QString> missingVisible;
    RasterTileLayer *map;
    QNetworkAccessManager network;
    QCache<QString, QImage> cache{32768}; // KiB
    QList<Request> pending;
    QSet<QString> active, wanted;

    QHash<QString, QList<Request>> children;
    QTimer refresh;

    void crop(const Request &r, const QImage &parent, int depth)
    {
        const int w = parent.width() >> depth, h = parent.height() >> depth;
        const int mask = (1 << depth) - 1;
        if (w && h)
            previews.insert(r.key, parent.copy((r.x & mask)*w, (r.y & mask)*h, w, h));
    }

    void preparePreview(const Request &r)
    {
        for (int d = 1; d <= qMin(3, r.z); ++d) {
            const int x = r.x >> d, y = r.y >> d;
            const auto key = QStringLiteral("%1/%2/%3").arg(r.z-d).arg(x).arg(y);
            // Keep the previous level available during zoom even without an LRU cache.
            const auto parent = images.constFind(key);
            const auto *image = parent != images.cend() ? &parent.value() : cache.object(key);
            if (d == 1) {
                auto &siblings = children[key];
                if (!image && siblings.isEmpty() && !active.contains(key))
                    pending.append({key, r.z-1, x, y});
                siblings.append(r);
            }
            if (image) {
                crop(r, *image, d);
                return;
            }
        }
    }

    void finish(const Request &r, QImage image, const QString &error = {})
    {
        active.remove(r.key);
        missingVisible.remove(r.key);
        if (!image.isNull()) {
            if (wanted.contains(r.key)) {
                images.insert(r.key, image);
                map->update();
            }
            bool changedPreview = previews.remove(r.key);
            const auto siblings = children.constFind(r.key);
            if (siblings != children.cend()) {
                images.insert(r.key, image);
                for (const auto &child : siblings.value()) {
                    if (!images.contains(child.key)) {
                        crop(child, image, 1);
                        changedPreview = true;
                    }
                }
                map->update();
            }
            // Coalesce software redraws while other tiles are still in flight.
            if (changedPreview && ready && !refresh.isActive())
                refresh.start(32);
            if (map->source()->memoryCacheEnabled)
                cache.insert(r.key, new QImage(image), int(image.sizeInBytes() / 1024 + 1));
        }
        pump();
        if (image.isNull() && wanted.contains(r.key))
            emit map->tileError(map->source()->tileUrl(r.z, r.x, r.y).adjusted(QUrl::RemoveQuery | QUrl::RemoveUserInfo),
                                error.isEmpty() ? QStringLiteral("Invalid tile image") : error);
    }

    void decode(const Request &r, QByteArray bytes, XyzTileSource::Generator render = {})
    {
        auto *watcher = new QFutureWatcher<QImage>(this);
        connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, r] {
            watcher->deleteLater();
            finish(r, watcher->result());
        });
        watcher->setFuture(QtConcurrent::run([r, bytes = std::move(bytes), render] {
            return render ? render(r.z, r.x, r.y) : QImage::fromData(bytes);
        }));
    }

    void pump()
    {
        while (!pending.isEmpty() && active.size() < 6) {
            const auto r = pending.takeFirst();
            active.insert(r.key);
            if (auto render = map->source()->generator()) {
                decode(r, {}, render);
                continue;
            }
            QNetworkRequest req(map->source()->tileUrl(r.z, r.x, r.y));
            req.setRawHeader("User-Agent", "QExtendedMap/0.7 (+https://github.com/heimusharper/QExtendedMap)");
            req.setTransferTimeout(15000);
            auto *manager = map->source()->diskCacheEnabled ? diskNetwork() : &network;
            auto *reply = manager->get(req);
            reply->setParent(this);
            connect(reply, &QNetworkReply::finished, this, [this, reply, r] {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                    finish(r, {}, QStringLiteral("HTTP %1 / Qt %2")
                        .arg(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt())
                        .arg(int(reply->error())));
                else
                    decode(r, reply->readAll());
            });
        }
        if (ready && pending.isEmpty() && active.isEmpty()) {
            refresh.stop();
            viewportReady = {};
            std::exchange(ready, {})();
        } else if (viewportReady && missingVisible.isEmpty()) {
            refresh.stop();
            std::exchange(viewportReady, {})();
        }
    }
};

RasterTileLayer::RasterTileLayer(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    connect(this, &QQuickItem::parentChanged, this, &RasterTileLayer::attach);
    connect(this, &QQuickItem::visibleChanged, this, &QQuickItem::polish);
    attach(parent);
}

RasterTileLayer::~RasterTileLayer()
{
    if (cancelled)
        *cancelled = true;
}

void RasterTileLayer::attach(QQuickItem *parent)
{
    if (cancelled)
        *cancelled = true;
    disconnect(viewConnection);
    if (auto *map = qobject_cast<ExtendedMap *>(parent))
        viewConnection = connect(map, &ExtendedMap::viewChanged, this, [this] {
            if (cancelled)
                *cancelled = true;
            polish();
        });
    polish();
}

void RasterTileLayer::setSource(XyzTileSource *value)
{
    if (tiles == value)
        return;
    if (tiles)
        disconnect(tiles, nullptr, this, nullptr);
    tiles = value;
    if (tiles) {
        connect(tiles, &XyzTileSource::changed, this, &RasterTileLayer::resetSource);
        connect(tiles, &QObject::destroyed, this, [this] {
            tiles = nullptr;
            resetSource();
            emit sourceChanged();
        });
    }
    resetSource();
    emit sourceChanged();
}

void RasterTileLayer::statistics(int tiles, double ms)
{
    if (count != tiles || elapsed != ms) {
        count = tiles;
        elapsed = ms;
        emit statisticsChanged();
    }
}

void RasterTileLayer::resetSource()
{
    if (cancelled)
        *cancelled = true;
    frame = {};
    mesh.reset();
    delete loader;
    loader = tiles ? new TileLoader(this) : nullptr;
    placements.clear();
    polish();
    update();
}

void RasterTileLayer::rememberView()
{
    auto *map = qobject_cast<ExtendedMap *>(parentItem());
    if (!map || map->size().isEmpty())
        return;
    const auto view = map->view();
    frameViewport = boundingRect();
    footprint.clear();
    for (auto pixel : QPolygonF(boundingRect()))
        footprint << view.screenToProjected(pixel);
    frameCrs = map->crs();
    frameModel = map->mapProjection();
    preview.reset();
}

void RasterTileLayer::warp(const WarpInput &input)
{
    cancelled = std::make_shared<std::atomic_bool>(false);
    QElapsedTimer timer;
    timer.start();
    auto *watcher = new QFutureWatcher<WarpPlan>(this);
    connect(watcher, &QFutureWatcher<WarpPlan>::finished, this, [this, watcher, timer, stop = cancelled] {
        watcher->deleteLater();
        if (*stop)
            return;
        const auto plan = watcher->result();
        statistics(plan.requests.size(), timer.nsecsElapsed() / 1e6);
        if (!plan.error.isEmpty()) {
            emit tileError({}, plan.error);
            return;
        }
        if (window() && window()->rendererInterface()->graphicsApi() != QSGRendererInterface::Software) {
            mesh = std::make_shared<WarpPlan>(plan);
            frame = {};
            placements.clear();
            rememberView();
            loader->select(plan.requests);
            update();
            return;
        }
        auto revision = std::make_shared<int>(0);
        auto draw = [this, plan, stop, revision]() {
            if (*stop)
                return;
            const int version = ++*revision;
            auto *result = new QFutureWatcher<QImage>(this);
            connect(result, &QFutureWatcher<QImage>::finished, this, [this, result, stop, revision, version] {
                result->deleteLater();
                if (*stop || version != *revision)
                    return;
                auto *map = qobject_cast<ExtendedMap *>(parentItem());
                if (!map || map->size().isEmpty())
                    return;
                rememberView();
                frame = result->result();
                placements = {{QString(), QRect(frame.offset(), frame.size()), 0, 1}};
                update();
            });
            result->setFuture(QtConcurrent::run([plan, images = loader->snapshot()] {
                return plan.render(images);
            }));
        };
        // Do not wait for slow offscreen tiles before showing the viewport.
        loader->select(plan.requests, draw, plan.visibleCount, draw);
        if (!*revision && !loader->previews.isEmpty())
            draw();
    });
    watcher->setFuture(QtConcurrent::run([input, stop = cancelled] {
        return WarpPlan::build(input, *stop);
    }));
}

void RasterTileLayer::updatePolish()
{
    if (cancelled)
        *cancelled = true;
    QElapsedTimer timer;
    timer.start();
    placements.clear();
    preview.reset();
    update();
    auto *map = qobject_cast<ExtendedMap *>(parentItem());
    if (!map || !isVisible() || map->size().isEmpty() || !tiles ||
        (tiles->urlTemplate().isEmpty() && !tiles->generator())) {
        mesh.reset();
        statistics(0, 0);
        if (loader)
            loader->select({});
        return;
    }
    setSize(map->size());
    int z = qMin(int(map->zoomLevel()), tiles->maximumZoomLevel());
    auto *wmts = qobject_cast<WmtsTileSource *>(tiles);
    const auto model = [](XyzTileSource::Projection p) {
        return p == XyzTileSource::WebMercator ? Mercator::Model::Web : Mercator::Model::Ellipsoidal;
    };
    const auto *raster = qobject_cast<GeoTiffSource *>(tiles);
    const bool customGrid = raster || (wmts && (!wmts->matrices.isEmpty() || !wmts->crs.isEmpty()));
    // One display tile at fractional zoom, bounded when overzooming a source.
    const double scale = std::exp2(map->zoomLevel() - std::floor(map->zoomLevel()));
    const int margin = qCeil(256 * scale);
    if (map->bearing() != 0 || map->tilt() != 0 || !map->crs().isEmpty() || customGrid) {
        // Keep the current selection until the new warp plan is ready.
        // select() then retains shared tiles even with the memory cache off.
        const double world = *Mercator(Mercator::Model::Web).horizontalPeriod();
        const int dimension = 1 << z;
        const double resolution = world / (256. * dimension);
        TileMatrix matrix{{-world/2, world/2}, dimension, dimension, {256, 256}, resolution, resolution};
        if (raster) {
            z = 0; // The file has one native pixel grid at every camera zoom.
            matrix = raster->grid();
        } else if (customGrid) {
            z = qMin(z, int(wmts->matrices.size()) - 1);
            const auto custom = wmts->matrix(z);
            if (!custom) {
                emit tileError({}, QStringLiteral("Missing or invalid WMTS matrix at level %1").arg(z));
                return;
            }
            matrix = *custom;
        }
        // Move the previous frame with the camera while the next plan is built.
        bool reuse = false;
        if ((mesh || !frame.isNull()) && frameCrs == map->crs() && frameModel == map->mapProjection()) {
            const auto view = map->view();
            QPolygonF next;
            for (const auto point : std::as_const(footprint)) {
                const auto p = view.projectedToScreen(point);
                if (!std::isfinite(p.x()) || !std::isfinite(p.y()))
                    break;
                next << p;
            }
            reuse = next.size() >= 4 && QTransform::quadToQuad(QPolygonF(frameViewport), next, preview);
            if (reuse && !mesh)
                placements.append({QString(), QRect(frame.offset(), frame.size()), 0, 1});
        }
        if (!reuse) {
            mesh.reset();
            frame = {};
            preview.reset();
        }
        warp({map->camera, map->crs(), raster ? raster->crs() : wmts ? wmts->crs : QString{},
              model(map->mapProjection()), model(tiles->projection()),
              map->crs().isEmpty() ? world/256 : map->baseResolution(), z, matrix, !customGrid,
              customGrid && !raster ? matrix.tileSize * scale : QSize(margin, margin),
              raster ? std::optional(raster->projectedToPixel()) : std::nullopt});
        return;
    }
    mesh.reset();
    frame = {};
    const int n = 1 << z;
    const auto &target = *map->projection;
    const Mercator sourceCrs(tiles->projection() == XyzTileSource::WebMercator
                             ? Mercator::Model::Web : Mercator::Model::Ellipsoidal);
    const bool native = map->mapProjection() == tiles->projection();
    const double world = *target.horizontalPeriod();
    const double half = world / 2;
    const double span = world / n;
    const TileMatrix grid{{-half, half}, n, n, {256, 256}, span / 256, span / 256};
    const auto view = map->view();
    const auto buffered = boundingRect().adjusted(-margin, -margin, margin, margin);
    const auto top = view.screenToProjected(buffered.topLeft());
    const auto bottom = view.screenToProjected(buffered.bottomRight());

    // Both XYZ grids share the same eastings. Invert the viewport into source
    // northings before choosing rows, including at the limits of coverage.
    const auto sourceY = [&](double y) {
        if (native)
            return y;
        const auto geo = target.inverse({0, y});
        const auto p = sourceCrs.forward(geo);
        return p ? p->y() : std::copysign(half, y);
    };
    const auto screenY = [&](double y) {
        if (!native)
            y = target.forward(sourceCrs.inverse({0, y}))->y();
        return view.projectedToScreen({0, y}).y();
    };
    const int left = int(std::floor((top.x() + half) / span));
    const int right = int(std::ceil((bottom.x() + half) / span));
    const int first = qMax(0, int(std::floor((half - sourceY(top.y())) / span)));
    const int end = qMin(n, int(std::ceil((half - sourceY(bottom.y())) / span)));

    QList<Request> requests, deferred;
    for (int y = first; y < end; ++y) {
        const double north = grid.bounds({0, y})->bottom(); // projected Y grows northward
        const auto at = [&](double v) { return screenY(north - v * span); };
        struct Strip { double v0, v1, top, bottom; };
        QList<Strip> strips;
        const auto split = [&](auto &self, Strip s, int depth) -> void {
            if (s.bottom <= buffered.top() || s.top >= buffered.bottom())
                return;
            if (!native && depth < 16) {
                // Test quarter points too: the equator is an inflection point.
                const auto error = [&](double f) {
                    return std::abs(at(std::lerp(s.v0, s.v1, f)) - std::lerp(s.top, s.bottom, f));
                };
                if (error(.5) > .125 || error(.25) > .125 || error(.75) > .125) {
                    const double v = (s.v0 + s.v1) / 2;
                    const double mid = at(v);
                    self(self, {s.v0, v, s.top, mid}, depth + 1);
                    self(self, {v, s.v1, mid, s.bottom}, depth + 1);
                    return;
                }
            }
            strips.append(s);
        };
        split(split, {0, 1, at(0), at(1)}, 0);
        if (strips.isEmpty())
            continue;
        for (int col = left; col < right; ++col) {
            const int x = (col % n + n) % n;
            const auto key = QStringLiteral("%1/%2/%3").arg(z).arg(x).arg(y);
            const auto tile = grid.bounds({x, y})->translated((col - x) * span, 0);
            const double x0 = view.projectedToScreen(tile.bottomLeft()).x();
            const double x1 = view.projectedToScreen(tile.topRight()).x();
            for (const auto &s : strips)
                placements.append({key, QRectF(x0, s.top, x1 - x0, s.bottom - s.top), s.v0, s.v1});
            const bool visible = x1 > 0 && x0 < width() && at(1) > 0 && at(0) < height();
            (visible ? requests : deferred).append({key, z, x, y});
        }
    }
    requests.append(deferred);
    loader->select(requests);
    statistics(requests.size(), timer.nsecsElapsed() / 1e6);
}

// All strips and repeated world copies of a tile share one GPU texture.
class TileRoot : public QSGTransformNode {
public:
    QHash<qint64, QSGTexture *> textures;
    QMultiHash<qint64, QSGImageNode *> nodes;
    QHash<QString, QSGGeometryNode *> batches;
    std::shared_ptr<WarpPlan> current;
    ~TileRoot() override
    {
        qDeleteAll(batches);
        qDeleteAll(nodes);
        qDeleteAll(textures);
    }
};

QSGNode *RasterTileLayer::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *root = old ? static_cast<TileRoot *>(old) : new TileRoot;
    root->setMatrix(QMatrix4x4(preview));
    if (root->current != mesh) {
        qDeleteAll(root->batches);
        root->batches.clear();
        root->current = mesh;
    }
    auto unused = std::exchange(root->nodes, {});
    auto previous = std::exchange(root->textures, {});
    if (mesh) {
        for (int i = 0; i < mesh->requests.size(); ++i) {
            const auto &key = mesh->requests[i].key;
            auto image = loader->images.value(key);
            if (image.isNull())
                image = loader->previews.value(key);
            if (image.isNull())
                continue;
            const auto id = image.cacheKey();
            auto *texture = root->textures.value(id);
            if (!texture) {
                texture = previous.take(id);
                if (!texture)
                    texture = window()->createTextureFromImage(image);
                if (!texture)
                    continue;
                root->textures.insert(id, texture);
            }
            if (auto *existing = root->batches.value(key)) {
                auto *material = static_cast<QSGTextureMaterial *>(existing->material());
                if (material->texture() != texture) {
                    material->setTexture(texture);
                    existing->markDirty(QSGNode::DirtyMaterial);
                }
                continue;
            }
            const auto &vertices = mesh->triangles.at(i);
            auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_TexturedPoint2D(),
                                             int(vertices.size()));
            geometry->setDrawingMode(QSGGeometry::DrawTriangles);
            auto *dest = geometry->vertexDataAsTexturedPoint2D();
            for (const auto &v : vertices)
                (dest++)->set(v.x, v.y, v.u, v.v);
            auto *material = new QSGTextureMaterial;
            material->setTexture(texture);
            material->setFiltering(QSGTexture::Linear);
            auto *node = new QSGGeometryNode;
            node->setGeometry(geometry);
            node->setMaterial(material);
            node->setFlag(QSGNode::OwnsGeometry);
            node->setFlag(QSGNode::OwnsMaterial);
            root->appendChildNode(node);
            root->batches.insert(key, node);
        }
    }
    for (const auto &p : placements) {
        auto image = p.key.isEmpty() ? frame : loader->images.value(p.key);
        if (image.isNull() && !p.key.isEmpty())
            image = loader->previews.value(p.key);
        if (image.isNull())
            continue;
        const auto key = image.cacheKey();
        auto *texture = root->textures.value(key);
        if (!texture) {
            texture = previous.take(key);
            if (!texture)
                texture = window()->createTextureFromImage(image);
            if (!texture)
                continue;
            root->textures.insert(key, texture);
        }
        auto *node = unused.take(key);
        if (!node) {
            node = window()->createImageNode();
            node->setOwnsTexture(false);
            node->setTexture(texture);
            node->setFiltering(QSGTexture::Linear);
            root->appendChildNode(node);
        }
        node->setSourceRect(0, p.v0 * image.height(), image.width(), (p.v1 - p.v0) * image.height());
        node->setRect(p.rect);
        root->nodes.insert(key, node);
    }
    qDeleteAll(unused);
    qDeleteAll(previous);
    return root;
}

} // namespace qem
