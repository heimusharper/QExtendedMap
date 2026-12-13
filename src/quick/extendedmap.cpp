#include "extendedmap.h"
#include "projprojection.h"
#include "rastertilelayer.h"
#include <cmath>

namespace qem {

ExtendedMap::ExtendedMap(QQuickItem *parent)
    : QQuickItem(parent), projection(std::make_shared<Mercator>(Mercator::Model::Web)),
      base(new RasterTileLayer(this))
{
    setClip(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    base->setZ(-1);
    connect(base, &RasterTileLayer::tileError, this, &ExtendedMap::tileError);
    connect(base, &RasterTileLayer::sourceChanged, this, [this] {
        if (source())
            connect(source(), &XyzTileSource::changed, this, &ExtendedMap::resetSource);
        resetSource();
        emit sourceChanged();
    });
}

XyzTileSource *ExtendedMap::source() const
{
    return base->source();
}

void ExtendedMap::setSource(XyzTileSource *value)
{
    if (source() == value)
        return;
    if (source())
        disconnect(source(), &XyzTileSource::changed, this, &ExtendedMap::resetSource);
    base->setSource(value);
}

void ExtendedMap::setCrs(const QString &value)
{
    const auto name = value.trimmed();
    if (name == customCrs)
        return;
    if (name.isEmpty()) {
        projection = std::make_shared<Mercator>(model == XyzTileSource::WebMercator
            ? Mercator::Model::Web : Mercator::Model::Ellipsoidal);
    } else {
        auto candidate = std::make_shared<ProjProjection>(name);
        if (!candidate->isValid() || !candidate->forward(center())) {
            emit crsError(QStringLiteral("Cannot project the current center into %1").arg(name));
            return;
        }
        projection = std::move(candidate);
    }
    customCrs = name;
    setCenter(center());
    emit crsChanged();
    emit viewChanged();
}

void ExtendedMap::setBaseResolution(double value)
{
    if (!std::isfinite(value) || value <= 0 || value == resolution)
        return;
    resolution = value;
    emit baseResolutionChanged();
    emit viewChanged();
}

void ExtendedMap::setProjection(XyzTileSource::Projection value)
{
    explicitProjection = value;
    resetSource();
}

void ExtendedMap::resetProjection()
{
    explicitProjection.reset();
    resetSource();
}

void ExtendedMap::resetSource()
{
    const auto selected = explicitProjection.value_or(
        source() ? source()->projection() : XyzTileSource::WebMercator);
    if (selected != model) {
        model = selected;
        if (!customCrs.isEmpty()) {
            emit projectionChanged();
            setZoomLevel(zoomLevel());
            return;
        }
        projection = std::make_shared<Mercator>(model == XyzTileSource::WebMercator
            ? Mercator::Model::Web : Mercator::Model::Ellipsoidal);
        setCenter(center());
        emit projectionChanged();
        emit viewChanged();
    }
    setZoomLevel(zoomLevel());
}

void ExtendedMap::setCenter(QGeoCoordinate value)
{
    if (!value.isValid())
        return;
    if (auto period = projection->horizontalPeriod()) {
        const auto limit = projection->inverse({0, *period / 2}).latitude();
        value.setLatitude(qBound(-limit, value.latitude(), limit));
    } else if (!projection->forward(value)) {
        return;
    }
    if (camera.center == value)
        return;
    camera.center = value;
    emit viewChanged();
    emit centerChanged();
}

void ExtendedMap::setBearing(double value)
{
    if (!std::isfinite(value))
        return;
    value = std::fmod(value, 360.);
    if (value < 0)
        value += 360;
    if (camera.bearing == value)
        return;
    camera.bearing = value;
    emit viewChanged();
    emit bearingChanged();
}

void ExtendedMap::setTilt(double value)
{
    if (!std::isfinite(value))
        return;
    value = qBound(0., value, 60.);
    if (camera.tilt == value)
        return;
    camera.tilt = value;
    emit viewChanged();
    emit tiltChanged();
}

void ExtendedMap::setZoomLevel(double value)
{
    if (!std::isfinite(value))
        return;
    value = qBound(0., value, source() ? double(source()->maximumZoomLevel()) : 24.);
    if (camera.zoomLevel == value)
        return;
    camera.zoomLevel = value;
    emit viewChanged();
    emit zoomLevelChanged();
}

MapTransform ExtendedMap::view() const
{
    return MapTransform(projection, camera, customCrs.isEmpty()
                        ? *projection->horizontalPeriod() / 256 : resolution);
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
    if (e->buttons() & Qt::RightButton) {
        setBearing(bearing() - delta.x() * .4);
        setTilt(tilt() + delta.y() * .3);
    } else if (!camera.viewport.isEmpty()) {
        const auto transform = view();
        const auto shift = transform.screenToProjected(last + delta)
                         - transform.screenToProjected(last);
        setCenter(projection->inverse(transform.screenToProjected({width()/2, height()/2}) + shift));
    }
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
    emit viewChanged();
}

} // namespace qem
