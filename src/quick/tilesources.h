#pragma once
#include "xyztilesource.h"
#include "tilematrix.h"
#include <QUrl>
#include <QVariantList>

namespace qem {

class WmtsTileSource : public XyzTileSource {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString layer MEMBER layer NOTIFY changed)
    Q_PROPERTY(QString style MEMBER style NOTIFY changed)
    Q_PROPERTY(QString format MEMBER format NOTIFY changed)
    Q_PROPERTY(QString matrixSet MEMBER matrixSet NOTIFY changed)
    Q_PROPERTY(QString crs MEMBER crs NOTIFY changed)
    Q_PROPERTY(QVariantList matrices MEMBER matrices NOTIFY changed)
public:
    QString layer, style = "default", format = "image/png", matrixSet, crs;
    QVariantList matrices;
    QUrl tileUrl(int z, int x, int y) const override;
    std::optional<TileMatrix> matrix(int z) const;
    Q_INVOKABLE void loadCapabilities(const QUrl &url);
    bool applyCapabilities(const QByteArray &xml, const QUrl &url, QString *error);
signals:
    void capabilitiesLoaded();
    void capabilitiesError(QString message);
private:
    quint64 revision = 0;
};

class MbTilesSource : public XyzTileSource {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl file MEMBER file NOTIFY changed)
public:
    QUrl file;
    Generator generator() const override;
    QUrl tileUrl(int, int, int) const override { return file; }
};

} // namespace qem
