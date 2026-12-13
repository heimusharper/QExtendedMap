#include "providers.h"
#include "projprojection.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QUrlQuery>
#include <cmath>

namespace {
constexpr int firstPublic = 5;
struct PublicLayer {
    QString name, url;
    int maxZoom;
    QString credit;
    bool geographic = false;
};
const QString osm = "<a href='https://www.openstreetmap.org/copyright'>© OpenStreetMap contributors</a>";
const QString nasa = "<a href='https://worldview.earthdata.nasa.gov/'>NASA EOSDIS GIBS · Terra MODIS · 15.06.2024</a>";
const QList<PublicLayer> layers = {
    {"OpenStreetMap · без ключа", "https://tile.openstreetmap.org/{z}/{x}/{y}.png", 19, osm},
    {"OpenTopoMap", "https://a.tile.opentopomap.org/{z}/{x}/{y}.png", 17,
     osm + ", SRTM · <a href='https://opentopomap.org/about'>© OpenTopoMap (CC BY-SA)</a>"},
    {"EOX Sentinel-2 · 2020", "https://tiles.maps.eox.at/wmts/1.0.0/s2cloudless-2020_3857/default/g/{z}/{y}/{x}.jpg", 14,
     "<a href='https://cloudless.eox.at/'>EOxCloudless</a> by EOX IT Services GmbH (Contains modified Copernicus Sentinel data 2020) · "
     "<a href='https://cloudless.eox.at/license-non-commercial'>CC BY-NC-SA 4.0</a>"},
    {"NASA MODIS · 3857", "https://gibs.earthdata.nasa.gov/wmts/epsg3857/best/MODIS_Terra_CorrectedReflectance_TrueColor/default/2024-06-15/GoogleMapsCompatible_Level9/{z}/{y}/{x}.jpg", 9, nasa},
    {"OpenRailwayMap", "https://tiles.openrailwaymap.org/standard/{z}/{x}/{y}.png", 19,
     osm + " · <a href='https://www.openrailwaymap.org/'>OpenRailwayMap</a> "
           "<a href='https://creativecommons.org/licenses/by-sa/2.0/'>CC BY-SA 2.0</a>"},
    {"OpenSeaMap", "https://tiles.openseamap.org/seamark/{z}/{x}/{y}.png", 17,
     osm + " · <a href='https://www.openseamap.org/'>OpenSeaMap</a>"},
    {"OSM Deutschland", "https://tile.openstreetmap.de/{z}/{x}/{y}.png", 18,
     osm + " · <a href='https://www.openstreetmap.de/'>OSM Deutschland</a>"},
    {"NASA MODIS · 4326", "https://gibs.earthdata.nasa.gov/wmts/epsg4326/best/MODIS_Terra_CorrectedReflectance_TrueColor/default/2024-06-15/{TileMatrixSet}/{TileMatrix}/{TileRow}/{TileCol}.jpg", 8, nasa, true}
};
}

QStringList DemoProvider::publicNames() const
{
    QStringList names;
    for (const auto &entry : layers)
        if (!entry.geographic || qem::ProjProjection::available)
            names.append(entry.name);
    return names;
}

QString DemoProvider::credit() const
{
    return mode >= firstPublic ? layers.value(mode - firstPublic).credit : QString();
}

DemoProvider::DemoProvider(QNetworkAccessManager *transport)
    : network(transport ? transport : new QNetworkAccessManager(this))
{
    debounce.setSingleShot(true);
    debounce.setInterval(350);
    renewal.setSingleShot(true);
    connect(&debounce, &QTimer::timeout, this, [this] { viewport(); });
    connect(&renewal, &QTimer::timeout, this, &DemoProvider::createSession);
}

void DemoProvider::report(QString value)
{
    message = value;
    emit messageChanged();
}

void DemoProvider::select(int choice, qem::ExtendedMap *map)
{
    ++generation;
    ++metadata;
    disconnect(moved);
    debounce.stop();
    renewal.stop();
    setUrlTemplate({});
    session.clear();
    copyright.clear();
    key.clear();
    view = map;
    mode = choice;
    matrices.clear();
    crs.clear();
    matrixSet.clear();
    setMaximumZoomLevel(19);
    diskCacheEnabled = mode >= firstPublic || (mode == 4 && qEnvironmentVariableIntValue("QEM_XYZ_DISK_CACHE") == 1);
    memoryCacheEnabled = mode == 4 || mode >= firstPublic;
    parentFallback = true;
    setProjection(mode == 2 ? EllipsoidalMercator : WebMercator);
    report({});
    if (!mode)
        return;
    if (mode >= firstPublic) {
        const auto entry = layers.value(mode - firstPublic);
        if (entry.url.isEmpty() || (entry.geographic && !qem::ProjProjection::available))
            return report("Источник недоступен");
        setMaximumZoomLevel(entry.maxZoom);
        if (entry.geographic) {
            crs = "EPSG:4326";
            matrixSet = "250m";
            // GIBS 250m uses a 288-degree root tile and partial edge tiles.
            for (int level = 0; level <= entry.maxZoom; ++level) {
                const double resolution = std::ldexp(0.5625, -level);
                matrices.append(QVariantMap{{"originX", -180.}, {"originY", 90.},
                    {"tileWidth", 512}, {"tileHeight", 512}, {"resolution", resolution},
                    {"columns", qCeil(360 / (512 * resolution))},
                    {"rows", qCeil(180 / (512 * resolution))}});
            }
        }
        setUrlTemplate(entry.url);
        return;
    }
    if (mode == 4) {
        const auto pattern = qEnvironmentVariable("QEM_XYZ_URL");
        if (!pattern.contains("{x}") || !pattern.contains("{y}") || !pattern.contains("{z}"))
            return report("Задайте QEM_XYZ_URL с {z}, {x}, {y}");
        setUrlTemplate(pattern);
        return;
    }
    const auto env = mode == 1 ? "GOOGLE_MAP_TILES_API_KEY" : "YANDEX_TILES_API_KEY";
    key = qEnvironmentVariable(env).trimmed();
    if (mode == 1) {
        moved = connect(map, &qem::ExtendedMap::viewChanged, this, [this] {
            ++metadata;
            debounce.start();
        });
        createSession();
    } else {
        setUrlTemplate("https://tiles.api-maps.yandex.ru/v1/tiles/");
    }
}

QUrl DemoProvider::tileUrl(int z, int x, int y) const
{
    if (!matrices.isEmpty())
        return WmtsTileSource::tileUrl(z, x, y);
    if (mode >= 4 || mode == 0)
        return XyzTileSource::tileUrl(z, x, y);
    QUrl url(urlTemplate());
    QUrlQuery query;
    if (mode == 1) {
        url.setPath(QString("/v1/2dtiles/%1/%2/%3").arg(z).arg(x).arg(y));
        query.addQueryItem("session", session);
        if (!key.isEmpty())
            query.addQueryItem("key", key);
    } else {
        query.addQueryItem("x", QString::number(x));
        query.addQueryItem("y", QString::number(y));
        query.addQueryItem("z", QString::number(z));
        query.addQueryItem("l", "map");
        query.addQueryItem("lang", "ru_RU");
        query.addQueryItem("projection", mode == 2 ? "wgs84_mercator" : "web_mercator");
        if (!key.isEmpty())
            query.addQueryItem("apikey", key);
    }
    url.setQuery(query);
    return url;
}

void DemoProvider::createSession()
{
    report("Google Maps · создание сессии…");
    QUrl url("https://tile.googleapis.com/v1/createSession");
    if (!key.isEmpty())
        url.setQuery(QUrlQuery{{"key", key}});
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    auto *reply = network->post(req, R"({"mapType":"roadmap","language":"ru","region":"RU"})");
    connect(reply, &QNetworkReply::finished, this, [this, reply, id = generation] {
        reply->deleteLater();
        if (id != generation)
            return;
        const auto json = QJsonDocument::fromJson(reply->readAll()).object();
        session = json.value("session").toString();
        if (session.isEmpty() || reply->error() != QNetworkReply::NoError) {
            setUrlTemplate({});
            return report(key.isEmpty() ? "Google требует ключ · попробуйте OpenStreetMap"
                                        : "Google Maps · ошибка сессии. Проверьте ключ");
        }
        const auto seconds = json.value("expiry").toVariant().toLongLong() - QDateTime::currentSecsSinceEpoch();
        renewal.start(int(qBound<qint64>(60LL, seconds - 300, 1209600LL)) * 1000);
        setUrlTemplate({});
        report("Google Maps · получение атрибуции…");
        viewport();
    });
}

void DemoProvider::viewport(bool alternate)
{
    if (!view || session.isEmpty() || view->size().isEmpty())
        return;
    double north = -90, south = 90, west = 180, east = -180;
    for (const auto &corner : QPolygonF(view->boundingRect())) {
        const auto geo = view->toCoordinate(corner);
        if (!geo.isValid())
            continue;
        north = qMax(north, geo.latitude());
        south = qMin(south, geo.latitude());
        east = qMax(east, geo.longitude());
        west = qMin(west, geo.longitude());
    }
    if (east - west > 180 || view->width() >= 256 * std::exp2(view->zoomLevel())) {
        west = -180;
        east = 180;
    }
    QUrl url(alternate ? "https://tile.googleapis.com/v1/viewport"
                       : "https://tile.googleapis.com/tile/v1/viewport");
    QUrlQuery query{{"session", session},
        {"zoom", QString::number(int(view->zoomLevel()))},
        {"north", QString::number(north,'f',9)}, {"south", QString::number(south,'f',9)},
        {"west", QString::number(west,'f',9)}, {"east", QString::number(east,'f',9)}};
    if (!key.isEmpty())
        query.addQueryItem("key", key);
    url.setQuery(query);
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    auto *reply = network->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, alternate, id = ++metadata] {
        reply->deleteLater();
        if (id != metadata)
            return;
        if (!alternate && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404)
            return viewport(true);
        copyright = QJsonDocument::fromJson(reply->readAll()).object().value("copyright").toString();
        if (copyright.isEmpty()) {
            setUrlTemplate({});
            return report("Google Maps · нет данных об авторстве");
        }
        report({});
        setUrlTemplate("https://tile.googleapis.com/v1/2dtiles/");
    });
}
