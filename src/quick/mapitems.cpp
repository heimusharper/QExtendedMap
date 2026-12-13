#include "mapitems.h"
#include "extendedmap.h"
#include <QPainter>
#include <cmath>

namespace qem {
namespace {
// Coalesce camera, geometry and style changes before Scene Graph synchronization.
void watchMap(QQuickItem *item)
{
    QObject::connect(item, &QQuickItem::parentChanged, item,
        [item, connection = QMetaObject::Connection{}](QQuickItem *parent) mutable {
            QObject::disconnect(connection);
            if (auto *map = qobject_cast<ExtendedMap *>(parent))
                connection = QObject::connect(map, &ExtendedMap::viewChanged, item, &QQuickItem::polish);
            item->polish();
        });
}
}

MapQuickItem::MapQuickItem() : content(new QQuickItem(this))
{
    watchMap(this);
    connect(this, &MapQuickItem::coordinateChanged, this, &QQuickItem::polish);
    connect(this, &MapQuickItem::anchorPointChanged, this, &QQuickItem::polish);
}

void MapQuickItem::setSourceItem(QQuickItem *item)
{
    if (item == source)
        return;
    disconnect(destroyedConnection);
    if (source)
        source->setParentItem(nullptr);
    source = item;
    if (source) {
        source->setParentItem(content);
        destroyedConnection = connect(item, &QObject::destroyed, this, [this] {
            source = nullptr;
            emit sourceItemChanged();
        });
    }
    polish();
    emit sourceItemChanged();
}

void MapQuickItem::updatePolish()
{
    auto *map = qobject_cast<ExtendedMap *>(parentItem());
    const auto point = map ? map->fromCoordinate(coordinate) : QPointF(qQNaN(), qQNaN());
    const bool valid = std::isfinite(point.x()) && std::isfinite(point.y());
    content->setVisible(valid);
    if (valid)
        setPosition(point - anchor);
}

MapShape::MapShape(bool isClosed) : closed(isClosed)
{
    watchMap(this);
    setAntialiasing(true);
    connect(&pen, &MapStroke::widthChanged, this, &QQuickItem::polish);
    connect(&pen, &MapStroke::colorChanged, this, &QQuickItem::update);
}

MapPolyline::MapPolyline() : MapShape(false)
{
    connect(this, &MapPolyline::pathChanged, this, &QQuickItem::polish);
}

MapPolygon::MapPolygon() : MapShape(true)
{
    connect(this, &MapPolygon::pathChanged, this, &QQuickItem::polish);
    connect(this, &MapPolygon::colorChanged, this, &QQuickItem::update);
}

MapCircle::MapCircle() : MapShape(true)
{
    connect(this, &MapCircle::centerChanged, this, &QQuickItem::polish);
    connect(this, &MapCircle::radiusChanged, this, &QQuickItem::polish);
    connect(this, &MapCircle::colorChanged, this, &QQuickItem::update);
}

QList<QGeoCoordinate> MapCircle::vertices() const
{
    QList<QGeoCoordinate> ring;
    if (!center.isValid() || !std::isfinite(radius) || radius <= 0)
        return ring;
    // A ring enclosing a pole cannot be closed in a single Mercator strip.
    if (radius >= center.distanceTo({center.latitude() < 0 ? -90. : 90., 0}))
        return ring;
    const auto *map = qobject_cast<ExtendedMap *>(parentItem());
    const auto edge = map->fromCoordinate(center.atDistanceAndAzimuth(radius, 0));
    const double pixels = (edge - map->fromCoordinate(center)).manhattanLength();
    if (!std::isfinite(pixels))
        return ring;
    const int count = int(qBound(48., std::ceil(5 * std::sqrt(pixels)), 2048.));
    ring.reserve(count);
    for (int i = 0; i < count; ++i)
        ring.append(center.atDistanceAndAzimuth(radius, i * 360. / count));
    return ring;
}

void MapShape::updatePolish()
{
    auto *map = qobject_cast<ExtendedMap *>(parentItem());
    const auto clear = [this] {
        geometry.clear();
        setSize({0, 0});
        update();
    };
    if (!map || map->size().isEmpty() || !std::isfinite(pen.width) || pen.width > 32767)
        return clear();
    const auto coordinates = vertices();
    if (coordinates.size() < (closed ? 3 : 2))
        return clear();

    const bool wrap = map->crs().isEmpty();
    const double world = 256 * std::exp2(map->zoomLevel());
    const auto camera = map->view();
    const auto transform = camera.topDown();
    // Unwrap paths in their flat plane before applying the camera homography.
    const auto viewport = map->boundingRect();
    const auto corners = QPolygonF(viewport);
    QPolygonF plane;
    for (auto point : corners)
        plane << transform.projectedToScreen(camera.screenToProjected(point));
    QTransform project;
    if (!QTransform::quadToQuad(plane, corners, project))
        return clear();
    QPainterPath path;
    for (const auto &coordinate : coordinates) {
        const auto projected = transform.fromCoordinate(coordinate);
        if (!projected)
            return clear();
        auto p = *projected;
        if (path.elementCount() == 0) {
            path.moveTo(p);
        } else {
            // Always join adjacent points through the shortest longitude interval.
            const double last = path.currentPosition().x();
            if (wrap)
                p.setX(last + std::remainder(p.x() - last, world));
            path.lineTo(p);
        }
    }
    if (closed)
        path.closeSubpath();

    const double margin = std::ceil(qMax(0., pen.width) / 2) + 1;
    const auto bounds = path.boundingRect().marginsAdded(QMarginsF(margin, margin, margin, margin));
    const auto first = wrap ? std::ceil((plane.boundingRect().left() - bounds.right()) / world) : 0;
    const auto last = wrap ? std::floor((plane.boundingRect().right() - bounds.left()) / world) : 0;
    geometry.clear();
    QRectF area;
    for (double i = first; i <= last; ++i) {
        const auto projected = project.map(path.translated(i * world, 0));
        const auto clip = viewport.intersected(projected.boundingRect().marginsAdded(
            QMarginsF(margin, margin, margin, margin)));
        if (!clip.isEmpty()) {
            geometry.addPath(projected);
            area |= clip;
        }
    }
    if (area.isEmpty())
        return clear();
    area = area.toAlignedRect();
    geometry.translate(-area.topLeft());
    setPosition(area.topLeft());
    setSize(area.size());
    update();
}

void MapShape::paint(QPainter *painter)
{
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(pen.width > 0 ? QPen(pen.color, pen.width, Qt::SolidLine,
                                        Qt::RoundCap, Qt::RoundJoin) : QPen(Qt::NoPen));
    painter->setBrush(fill);
    painter->drawPath(geometry);
}

} // namespace qem
