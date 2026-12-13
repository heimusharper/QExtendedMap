#include "rastertilelayer.h"
#include "extendedmap.h"
#include "tilematrix.h"
#include <utility>
#include <QCache>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QtConcurrentRun>
#include <cmath>

namespace qem {

struct Request {
    QString key;
    int z, x, y;
};

// One loader per source revision. Destroying it disconnects all stale callbacks.
class TileLoader : public QObject {
public:
    explicit TileLoader(RasterTileLayer *item) : QObject(item), map(item) {}
    QHash<QString, QImage> images;

    void select(const QList<Request> &requests)
    {
        pending.clear();
        wanted.clear();
        for (const auto &r : requests) {
            if (wanted.contains(r.key))
                continue;
            wanted.insert(r.key);
            if (images.contains(r.key) || active.contains(r.key))
                continue;
            if (auto *image = cache.object(r.key))
                images.insert(r.key, *image);
            else
                pending.append(r);
        }
        images.removeIf([this](auto it) { return !wanted.contains(it.key()); });
        pump();
    }

private:
    RasterTileLayer *map;
    QNetworkAccessManager network;
    QCache<QString, QImage> cache{32768}; // KiB
    QList<Request> pending;
    QSet<QString> active, wanted;

    void finish(const Request &r, QImage image, const QString &error = {})
    {
        active.remove(r.key);
        if (!image.isNull()) {
            if (wanted.contains(r.key)) {
                images.insert(r.key, image);
                map->update();
            }
            cache.insert(r.key, new QImage(image), int(image.sizeInBytes() / 1024 + 1));
        }
        pump();
        if (image.isNull() && wanted.contains(r.key))
            emit map->tileError(map->source()->tileUrl(r.z, r.x, r.y),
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
            req.setTransferTimeout(15000);
            auto *reply = network.get(req);
            connect(reply, &QNetworkReply::finished, this, [this, reply, r] {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                    finish(r, {}, reply->errorString());
                else
                    decode(r, reply->readAll());
            });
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

void RasterTileLayer::attach(QQuickItem *parent)
{
    disconnect(viewConnection);
    if (auto *map = qobject_cast<ExtendedMap *>(parent))
        viewConnection = connect(map, &ExtendedMap::viewChanged, this, &QQuickItem::polish);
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

void RasterTileLayer::resetSource()
{
    delete loader;
    loader = tiles ? new TileLoader(this) : nullptr;
    placements.clear();
    polish();
    update();
}

void RasterTileLayer::updatePolish()
{
    placements.clear();
    update();
    auto *map = qobject_cast<ExtendedMap *>(parentItem());
    if (!map || !isVisible() || map->size().isEmpty() || !tiles ||
        (tiles->urlTemplate().isEmpty() && !tiles->generator())) {
        if (loader)
            loader->select({});
        return;
    }
    setSize(map->size());
    const int z = qMin(int(map->zoomLevel()), tiles->maximumZoomLevel());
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
    const auto top = view.screenToProjected({0, 0});
    const auto bottom = view.screenToProjected({width(), height()});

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

    QList<Request> requests;
    for (int y = first; y < end; ++y) {
        const double north = grid.bounds({0, y})->bottom(); // projected Y grows northward
        const auto at = [&](double v) { return screenY(north - v * span); };
        struct Strip { double v0, v1, top, bottom; };
        QList<Strip> strips;
        const auto split = [&](auto &self, Strip s, int depth) -> void {
            if (s.bottom <= 0 || s.top >= height())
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
            requests.append({key, z, x, y});
        }
    }
    loader->select(requests);
}

// All strips and repeated world copies of a tile share one GPU texture.
class TileRoot : public QSGTransformNode {
public:
    QHash<qint64, QSGTexture *> textures;
    QMultiHash<qint64, QSGImageNode *> nodes;
    ~TileRoot() override
    {
        qDeleteAll(nodes);
        qDeleteAll(textures);
    }
};

QSGNode *RasterTileLayer::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *root = old ? static_cast<TileRoot *>(old) : new TileRoot;
    auto unused = std::exchange(root->nodes, {});
    auto previous = std::exchange(root->textures, {});
    for (const auto &p : placements) {
        const auto image = loader->images.value(p.key);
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
