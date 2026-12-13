#pragma once

#include "extendedmap.h"
#include "tilematrix.h"
#include <QGeoCoordinate>
#include <QTransform>
#include <QUrl>

namespace qem {

class GeoTiffSource : public XyzTileSource {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl file READ file WRITE setFile NOTIFY fileChanged)
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QString errorString READ errorString NOTIFY changed)
    Q_PROPERTY(QString crs READ crs NOTIFY changed)
    Q_PROPERTY(QSize rasterSize READ rasterSize NOTIFY changed)
    Q_PROPERTY(QGeoCoordinate center READ center NOTIFY changed)
public:
    using XyzTileSource::XyzTileSource;
    bool supported() const;
    QUrl file() const { return url; }
    void setFile(const QUrl &value);
    bool ready() const { return !pixels.isNull(); }
    QString errorString() const { return problem; }
    QString crs() const { return projectionId; }
    QSize rasterSize() const { return pixels.size(); }
    QGeoCoordinate center() const { return midpoint; }
    Q_INVOKABLE bool fitToMap(qem::ExtendedMap *map) const;
    QTransform projectedToPixel() const { return inverse; }
    TileMatrix grid() const;
    Generator generator() const override;
    QUrl tileUrl(int, int, int) const override { return url; }
signals:
    void fileChanged();
    void loaded();
private:
    QUrl url;
    quint64 revision = 0;
    QImage pixels;
    QString problem, projectionId;
    QTransform inverse;
    QGeoCoordinate midpoint;
    QList<QGeoCoordinate> corners;
};
}
