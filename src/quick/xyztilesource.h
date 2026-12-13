#pragma once

#include <QtQml/qqmlregistration.h>
#include <QImage>
#include <QObject>
#include <functional>

namespace qem {

class XyzTileSource : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool diskCacheEnabled MEMBER diskCacheEnabled NOTIFY changed)
    Q_PROPERTY(bool memoryCacheEnabled MEMBER memoryCacheEnabled NOTIFY changed)
    Q_PROPERTY(bool parentFallback MEMBER parentFallback NOTIFY changed)
    Q_PROPERTY(QString urlTemplate READ urlTemplate WRITE setUrlTemplate NOTIFY changed)
    Q_PROPERTY(Projection projection READ projection WRITE setProjection NOTIFY changed)
    Q_PROPERTY(int maximumZoomLevel READ maximumZoomLevel WRITE setMaximumZoomLevel NOTIFY changed)
public:
    enum Projection { WebMercator, EllipsoidalMercator };
    Q_ENUM(Projection)
    bool diskCacheEnabled = false;
    bool memoryCacheEnabled = true;
    bool parentFallback = true;
    using Generator = std::function<QImage(int, int, int)>;
    using QObject::QObject;
    QString urlTemplate() const { return pattern; }
    Projection projection() const { return model; }
    int maximumZoomLevel() const { return maximum; }
    void setUrlTemplate(const QString &value);
    void setProjection(Projection value);
    void setMaximumZoomLevel(int value);
    // Copied to a worker thread. Must not capture GUI objects.
    virtual Generator generator() const { return {}; }
    virtual QUrl tileUrl(int z, int x, int y) const;
signals:
    void changed();
private:
    QString pattern;
    Projection model = WebMercator;
    int maximum = 19;
};

} // namespace qem
