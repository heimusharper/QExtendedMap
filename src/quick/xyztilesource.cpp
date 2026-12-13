#include "xyztilesource.h"
#include <QUrl>

namespace qem {

void XyzTileSource::setUrlTemplate(const QString &value)
{
    if (pattern == value)
        return;
    pattern = value;
    emit changed();
}

void XyzTileSource::setProjection(Projection value)
{
    if (model == value)
        return;
    model = value;
    emit changed();
}

void XyzTileSource::setMaximumZoomLevel(int value)
{
    value = qBound(0, value, 24);
    if (maximum == value)
        return;
    maximum = value;
    emit changed();
}

QUrl XyzTileSource::tileUrl(int z, int x, int y) const
{
    return QUrl(QString(pattern).replace("{z}", QString::number(z))
                                .replace("{x}", QString::number(x))
                                .replace("{y}", QString::number(y)));
}

} // namespace qem
