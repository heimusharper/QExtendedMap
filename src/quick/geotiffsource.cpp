#include "geotiffsource.h"
#include "projprojection.h"
#include <QFutureWatcher>
#include <QTemporaryFile>
#include <QtConcurrentRun>
#include <cmath>
#include <mutex>
#ifdef QEM_GEOTIFF
#include <geotiff.h>
#include <xtiffio.h>
#include <geovalues.h>
#endif

namespace qem {
namespace {
constexpr int edge = 512;
struct Raster {
    Raster(QString message = {}) : error(message) {}
    QString error, crs;
    QImage pixels;
    QTransform inverse;
    QGeoCoordinate center;
    QList<QGeoCoordinate> corners;
};

Raster readRaster(const QUrl &url)
{
#ifndef QEM_GEOTIFF
    Q_UNUSED(url);
    return {"GeoTIFF support is disabled"};
#else
    std::unique_ptr<QTemporaryFile> temporary;
    QString path = url.toLocalFile();
    if (url.scheme() == "qrc") {
        temporary.reset(QTemporaryFile::createNativeFile(":" + url.path()));
        if (temporary)
            path = temporary->fileName();
    }
    if (path.isEmpty())
        return {"Expected a local GeoTIFF file"};
    static std::once_flag init;
    std::call_once(init, XTIFFInitialize);
    const auto name = QFile::encodeName(path);
#if TIFFLIB_VERSION > 20220520
    std::unique_ptr<TIFFOpenOptions, decltype(&TIFFOpenOptionsFree)> options(
        TIFFOpenOptionsAlloc(), TIFFOpenOptionsFree);
    if (!options)
        return {"Cannot allocate TIFF options"};
    TIFFOpenOptionsSetMaxSingleMemAlloc(options.get(), 128*1024*1024);
    // GDAL metadata tags are expected. Forward unrelated warnings to libtiff.
    TIFFOpenOptionsSetWarningHandlerExtR(options.get(),
        [](TIFF *, void *, const char *, const char *format, va_list args) -> int {
            va_list copy;
            va_copy(copy, args);
            const auto warning = QString::vasprintf(format, copy);
            va_end(copy);
            return warning.contains("tag 42112 ") || warning.contains("tag 42113 ");
        }, nullptr);
    auto *handle = TIFFOpenExt(name.constData(), "r", options.get());
#else
    auto *handle = TIFFOpen(name.constData(), "r");
#endif
    std::unique_ptr<TIFF, decltype(&TIFFClose)> tif(handle, TIFFClose);
    if (!tif)
        return {"Cannot open TIFF"};
    auto *t = tif.get();
    uint32_t w = 0, h = 0;
    uint16_t orientation = 0, bits = 0;
    TIFFGetFieldDefaulted(t, TIFFTAG_ORIENTATION, &orientation);
    TIFFGetFieldDefaulted(t, TIFFTAG_BITSPERSAMPLE, &bits);
    if (!TIFFGetField(t, TIFFTAG_IMAGEWIDTH, &w) || !TIFFGetField(t, TIFFTAG_IMAGELENGTH, &h)
        || !w || !h || w > 16384 || h > 16384 || quint64(w)*h > 32*1024*1024)
        return {"GeoTIFF exceeds 32 Mi pixels or 16384 px per side"};
    if (orientation != ORIENTATION_TOPLEFT)
        return {"Unsupported TIFF orientation"};

    std::unique_ptr<GTIF, decltype(&GTIFFree)> geo(GTIFNew(t), GTIFFree);
    unsigned short epsg = 0, type = 0, registration = 1;
    if (!geo || !GTIFKeyGetSHORT(geo.get(), GTModelTypeGeoKey, &type, 0, 1)
        || (type != ModelTypeProjected && type != ModelTypeGeographic)
        || !GTIFKeyGetSHORT(geo.get(), type == ModelTypeProjected ? ProjectedCSTypeGeoKey
                                                                  : GeographicTypeGeoKey, &epsg, 0, 1)
        || !epsg || epsg == KvUserDefined)
        return {"GeoTIFF needs a geographic or projected EPSG code"};
    Raster result;
    result.crs = QString("EPSG:%1").arg(epsg);
    ProjProjection projection(result.crs);
    if (!projection.isValid())
        return {"Unknown GeoTIFF CRS " + result.crs};
    GTIFKeyGetSHORT(geo.get(), GTRasterTypeGeoKey, &registration, 0, 1);
    // Convert pixel edges, including the half-pixel offset for point samples.
    const double offset = registration == RasterPixelIsPoint ? -.5 : 0.;
    const auto model = [&](double x, double y) {
        x += offset;
        y += offset;
        if (!GTIFImageToPCS(geo.get(), &x, &y))
            return QPointF(qQNaN(), qQNaN());
        return QPointF(x,y);
    };
    const auto origin = model(0,0);
    const auto dx = (model(w,0) - origin) / w;
    const auto dy = (model(0,h) - origin) / h;
    const QTransform forward(dx.x(), dx.y(), dy.x(), dy.y(), origin.x(), origin.y());
    bool ok = false;
    result.inverse = forward.inverted(&ok);
    if (!ok || !std::isfinite(forward.determinant()))
        return {"Invalid GeoTIFF transform"};
    result.center = projection.inverse(model(w*.5,h*.5));
    if (!result.center.isValid())
        return {"Invalid GeoTIFF center"};
    for (auto point : {origin, model(w,0), model(w,h), model(0,h)}) {
        auto corner = projection.inverse(point);
        if (!corner.isValid())
            return {"Invalid GeoTIFF extent"};
        result.corners.append(corner);
    }

    // libtiff registers unrecognized GDAL_NODATA ASCII tags with a 32-bit count.
    int nodata = -1;
    uint32_t count = 0;
    char *value = nullptr;
    const auto *field = TIFFFindField(t, 42113, TIFF_ASCII);
    if (bits == 8 && field && TIFFFieldPassCount(field) && TIFFFieldReadCount(field) == TIFF_VARIABLE2
        && TIFFGetField(t, 42113, &count, &value) && value && count && count < 64) {
        const int parsed = QByteArray(value, count).split('\0').first().toInt(&ok);
        if (ok)
            nodata = parsed;
    }
    result.pixels = QImage(w, h, QImage::Format_ARGB32_Premultiplied);
    if (result.pixels.isNull())
        return {"Cannot allocate GeoTIFF image"};
    auto *data = reinterpret_cast<uint32_t *>(result.pixels.bits());
    if (!TIFFReadRGBAImageOriented(t, w, h, data, ORIENTATION_TOPLEFT, 1))
        return {"Cannot decode GeoTIFF image"};
    for (uint32_t i = 0; i < w*h; ++i) {
        const auto v = data[i];
        const int r = TIFFGetR(v), g = TIFFGetG(v), b = TIFFGetB(v);
        data[i] = r == nodata && g == nodata && b == nodata ? 0 : qRgba(r,g,b,TIFFGetA(v));
    }
    return result;
#endif
}
}

bool GeoTiffSource::supported() const
{
#ifdef QEM_GEOTIFF
    return true;
#else
    return false;
#endif
}

void GeoTiffSource::setFile(const QUrl &value)
{
    if (value == url)
        return;
    url = value;
    const auto id = ++revision;
    pixels = {};
    projectionId.clear();
    corners.clear();
    midpoint = {};
    problem.clear();
    emit fileChanged();
    emit changed();
    if (value.isEmpty())
        return;
    auto *watcher = new QFutureWatcher<Raster>(this);
    connect(watcher, &QFutureWatcher<Raster>::finished, this, [this, watcher, id] {
        watcher->deleteLater();
        if (id != revision)
            return;
        const auto raster = watcher->result();
        problem = raster.error;
        projectionId = raster.crs;
        pixels = raster.pixels;
        inverse = raster.inverse;
        midpoint = raster.center;
        corners = raster.corners;
        emit changed();
        if (ready())
            emit loaded();
    });
    watcher->setFuture(QtConcurrent::run(readRaster, value));
}

TileMatrix GeoTiffSource::grid() const
{
    return {{0,0}, (pixels.width()+edge-1)/edge, (pixels.height()+edge-1)/edge,
            {edge,edge}, 1,1};
}

XyzTileSource::Generator GeoTiffSource::generator() const
{
    if (!ready())
        return {};
    return [image = pixels](int, int x, int y) {
        return image.copy(x*edge, y*edge, edge, edge);
    };
}

bool GeoTiffSource::fitToMap(ExtendedMap *map) const
{
    if (!ready() || !map || map->size().isEmpty())
        return false;
    map->setTilt(0);
    map->setBearing(0);
    map->setCenter(midpoint);
    double factor = 0;
    for (const auto &corner : corners) {
        const auto p = map->fromCoordinate(corner);
        if (!std::isfinite(p.x()) || !std::isfinite(p.y()))
            return false;
        factor = qMax(factor, qMax(std::abs(2*p.x()/map->width()-1),
                                   std::abs(2*p.y()/map->height()-1)));
    }
    if (!(factor > 0))
        return false;
    map->setZoomLevel(map->zoomLevel() + std::log2(.92 / factor));
    return true;
}
}
