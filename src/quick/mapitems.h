#pragma once

#include <QGeoCoordinate>
#include <QPainterPath>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

namespace qem {

class MapQuickItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QGeoCoordinate coordinate MEMBER coordinate NOTIFY coordinateChanged)
    Q_PROPERTY(QPointF anchorPoint MEMBER anchor NOTIFY anchorPointChanged)
    Q_PROPERTY(QQuickItem *sourceItem READ sourceItem WRITE setSourceItem NOTIFY sourceItemChanged)
public:
    MapQuickItem();
    QQuickItem *sourceItem() const { return source; }
    void setSourceItem(QQuickItem *item);
signals:
    void coordinateChanged();
    void anchorPointChanged();
    void sourceItemChanged();
protected:
    void updatePolish() override;
private:
    QGeoCoordinate coordinate;
    QPointF anchor;
    QPointer<QQuickItem> source;
    QQuickItem *content;
    QMetaObject::Connection destroyedConnection;
};

class MapStroke : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QColor color MEMBER color NOTIFY colorChanged)
    Q_PROPERTY(double width MEMBER width NOTIFY widthChanged)
public:
    QColor color = Qt::black;
    double width = 1;
signals:
    void colorChanged();
    void widthChanged();
};

class MapShape : public QQuickPaintedItem {
    Q_OBJECT
    QML_ANONYMOUS
public:
    void paint(QPainter *painter) override;
protected:
    explicit MapShape(bool closed);
    virtual QList<QGeoCoordinate> vertices() const = 0;
    void updatePolish() override;
    MapStroke *stroke() { return &pen; }
    QColor fill = Qt::transparent;
private:
    const bool closed;
    MapStroke pen;
    QPainterPath geometry;
};

class MapPolyline : public MapShape {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QList<QGeoCoordinate> path MEMBER path NOTIFY pathChanged)
    Q_PROPERTY(MapStroke *line READ stroke CONSTANT)
public:
    MapPolyline();
signals:
    void pathChanged();
private:
    QList<QGeoCoordinate> path;
    QList<QGeoCoordinate> vertices() const override { return path; }
};

class MapPolygon : public MapShape {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QList<QGeoCoordinate> path MEMBER path NOTIFY pathChanged)
    Q_PROPERTY(MapStroke *border READ stroke CONSTANT)
    Q_PROPERTY(QColor color MEMBER fill NOTIFY colorChanged)
public:
    MapPolygon();
signals:
    void pathChanged();
    void colorChanged();
private:
    QList<QGeoCoordinate> path;
    QList<QGeoCoordinate> vertices() const override { return path; }
};

class MapCircle : public MapShape {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QGeoCoordinate center MEMBER center NOTIFY centerChanged)
    Q_PROPERTY(double radius MEMBER radius NOTIFY radiusChanged)
    Q_PROPERTY(MapStroke *border READ stroke CONSTANT)
    Q_PROPERTY(QColor color MEMBER fill NOTIFY colorChanged)
public:
    MapCircle();
signals:
    void centerChanged();
    void radiusChanged();
    void colorChanged();
private:
    QGeoCoordinate center;
    double radius = 0;
    QList<QGeoCoordinate> vertices() const override;
};

} // namespace qem
