#pragma once

#include "xyztilesource.h"
#include <QQuickItem>

namespace qem {

class TileLoader;

class RasterTileLayer : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(XyzTileSource *source READ source WRITE setSource NOTIFY sourceChanged)
public:
    explicit RasterTileLayer(QQuickItem *parent = nullptr);
    XyzTileSource *source() const { return tiles; }
    void setSource(XyzTileSource *value);
signals:
    void sourceChanged();
    void tileError(QUrl url, QString message);
protected:
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *, UpdatePaintNodeData *) override;
private:
    void resetSource();
    void attach(QQuickItem *parent);
    QMetaObject::Connection viewConnection;
    XyzTileSource *tiles = nullptr;
    TileLoader *loader = nullptr;
    struct Placement {
        QString key;
        QRectF rect;
        double v0, v1;
    };
    QList<Placement> placements;
};

} // namespace qem
