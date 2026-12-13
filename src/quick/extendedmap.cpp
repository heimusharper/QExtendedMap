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
    explicit TileLoader(ExtendedMap *item) : QObject(item), map(item) {}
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
    ExtendedMap *map;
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

ExtendedMap::ExtendedMap(QQuickItem *parent)
    : QQuickItem(parent), projection(std::make_shared<Mercator>(Mercator::Model::Web))
{
    setFlag(ItemHasContents);
    setClip(true);
    setAcceptedMouseButtons(Qt::LeftButton);
}

void ExtendedMap::setSource(XyzTileSource *value)
{
    if (tiles == value)
        return;
    if (tiles)
        disconnect(tiles, nullptr, this, nullptr);
    tiles = value;
    if (tiles) {
        connect(tiles, &XyzTileSource::changed, this, &ExtendedMap::resetSource);
        connect(tiles, &QObject::destroyed, this, [this] {
            tiles = nullptr;
            resetSource();
            emit sourceChanged();
        });
    }
    resetSource();
    emit sourceChanged();
}

void ExtendedMap::resetSource()
{
    delete loader;
    loader = tiles ? new TileLoader(this) : nullptr;
    visible.clear();
    projection = std::make_shared<Mercator>(
        tiles && tiles->projection() == XyzTileSource::EllipsoidalMercator
        ? Mercator::Model::Ellipsoidal : Mercator::Model::Web);
    setCenter(center());
    setZoomLevel(zoomLevel());
    polish();
    emit viewChanged();
    update();
}

void ExtendedMap::setCenter(QGeoCoordinate value)
{
    if (!value.isValid())
        return;
    const auto limit = projection->inverse({0, *projection->horizontalPeriod() / 2}).latitude();
    value.setLatitude(qBound(-limit, value.latitude(), limit));
    if (camera.center == value)
        return;
    camera.center = value;
    polish();
    emit viewChanged();
    emit centerChanged();
}

void ExtendedMap::setZoomLevel(double value)
{
    if (!std::isfinite(value))
        return;
    value = qBound(0., value, tiles ? double(tiles->maximumZoomLevel()) : 24.);
    if (camera.zoomLevel == value)
        return;
    camera.zoomLevel = value;
    polish();
    emit viewChanged();
    emit zoomLevelChanged();
}

MapTransform ExtendedMap::view() const
{
    return MapTransform(projection, camera, *projection->horizontalPeriod() / 256);
}

QPointF ExtendedMap::fromCoordinate(QGeoCoordinate geo) const
{
    const QPointF invalid(qQNaN(), qQNaN());
    return camera.viewport.isEmpty() ? invalid : view().fromCoordinate(geo).value_or(invalid);
}

QGeoCoordinate ExtendedMap::toCoordinate(QPointF point) const
{
    return camera.viewport.isEmpty() ? QGeoCoordinate{} : view().toCoordinate(point);
}

void ExtendedMap::pan(double dx, double dy)
{
    if (!camera.viewport.isEmpty())
        setCenter(view().toCoordinate({width() / 2 + dx, height() / 2 + dy}));
}

void ExtendedMap::zoomAt(QPointF pixel, double level)
{
    if (camera.viewport.isEmpty())
        return;
    const auto anchor = view().screenToProjected(pixel);
    setZoomLevel(level);
    const auto after = view();
    setCenter(projection->inverse(after.screenToProjected({width()/2, height()/2})
                                  + (anchor - after.screenToProjected(pixel))));
}

void ExtendedMap::mousePressEvent(QMouseEvent *e)
{
    last = e->position();
    e->accept();
}

void ExtendedMap::mouseMoveEvent(QMouseEvent *e)
{
    const auto delta = last - e->position();
    last = e->position();
    pan(delta.x(), delta.y());
}

void ExtendedMap::wheelEvent(QWheelEvent *e)
{
    zoomAt(e->position(), zoomLevel() + e->angleDelta().y() / 120.);
    e->accept();
}

void ExtendedMap::geometryChange(const QRectF &rect, const QRectF &old)
{
    QQuickItem::geometryChange(rect, old);
    camera.viewport = rect.size();
    polish();
    emit viewChanged();
}

void ExtendedMap::updatePolish()
{
    visible.clear();
    update();
    if (!tiles || camera.viewport.isEmpty() ||
        (tiles->urlTemplate().isEmpty() && !tiles->generator()))
        return;
    const int z = int(zoomLevel());
    const int n = 1 << z;
    const double world = *projection->horizontalPeriod();
    const double span = world / n;
    const TileMatrix grid{{-world/2, world/2}, n, n, {256, 256}, span/256, span/256};
    const auto transform = view();
    const auto top = transform.screenToProjected({0, 0});
    const auto bottom = transform.screenToProjected({width(), height()});
    const int left = int(std::floor((top.x() + world/2) / span));
    const int right = int(std::ceil((bottom.x() + world/2) / span));
    const int first = qMax(0, int(std::floor((world/2 - top.y()) / span)));
    const int end = qMin(n, int(std::ceil((world/2 - bottom.y()) / span)));
    QList<Request> requests;
    for (int y = first; y < end; ++y) {
        for (int col = left; col < right; ++col) {
            const int x = (col % n + n) % n;
            const auto key = QStringLiteral("%1/%2/%3").arg(z).arg(x).arg(y);
            // Projected Y grows northward, so QRectF::bottomLeft is north-west.
            const auto bounds = grid.bounds({x, y})->translated((col - x) * span, 0);
            const auto a = transform.projectedToScreen(bounds.bottomLeft());
            const auto b = transform.projectedToScreen(bounds.topRight());
            visible.append({key, QRectF(a, b)});
            requests.append({key, z, x, y});
        }
    }
    loader->select(requests);
}

class TileRoot : public QSGTransformNode {
public:
    QMultiHash<qint64, QSGImageNode *> nodes;
};

QSGNode *ExtendedMap::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *root = old ? static_cast<TileRoot *>(old) : new TileRoot;
    auto unused = std::exchange(root->nodes, {});
    for (const auto &p : visible) {
        const auto image = loader->images.value(p.key);
        if (image.isNull())
            continue;
        auto *node = unused.take(image.cacheKey());
        if (!node) {
            auto *texture = window()->createTextureFromImage(image);
            if (!texture)
                continue;
            node = window()->createImageNode();
            node->setOwnsTexture(true);
            node->setTexture(texture);
            node->setFiltering(QSGTexture::Linear);
            root->appendChildNode(node);
        }
        node->setRect(p.rect);
        root->nodes.insert(image.cacheKey(), node);
    }
    qDeleteAll(unused);
    return root;
}

} // namespace qem
