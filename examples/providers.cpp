#include "providers.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QUrlQuery>
#include <cmath>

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
    diskCacheEnabled = mode == 4 && qEnvironmentVariableIntValue("QEM_XYZ_DISK_CACHE") == 1;
    memoryCacheEnabled = parentFallback = mode == 4;
    setProjection(mode == 2 ? EllipsoidalMercator : WebMercator);
    report({});
    if (!mode)
        return;
    if (mode == 4) {
        const auto pattern = qEnvironmentVariable("QEM_XYZ_URL");
        if (!pattern.contains("{x}") || !pattern.contains("{y}") || !pattern.contains("{z}"))
            return report("Задайте QEM_XYZ_URL с {z}, {x}, {y}");
        setUrlTemplate(pattern);
        return;
    }
    const auto env = mode == 1 ? "GOOGLE_MAP_TILES_API_KEY" : "YANDEX_TILES_API_KEY";
    key = qEnvironmentVariable(env).trimmed();
    if (key.isEmpty())
        return report(QStringLiteral("Нужен ключ %1").arg(env));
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
    if (mode == 4 || mode == 0)
        return XyzTileSource::tileUrl(z, x, y);
    QUrl url(urlTemplate());
    QUrlQuery query;
    if (mode == 1) {
        url.setPath(QString("/v1/2dtiles/%1/%2/%3").arg(z).arg(x).arg(y));
        query.addQueryItem("session", session);
        query.addQueryItem("key", key);
    } else {
        query.addQueryItem("x", QString::number(x));
        query.addQueryItem("y", QString::number(y));
        query.addQueryItem("z", QString::number(z));
        query.addQueryItem("l", "map");
        query.addQueryItem("lang", "ru_RU");
        query.addQueryItem("projection", mode == 2 ? "wgs84_mercator" : "web_mercator");
        query.addQueryItem("apikey", key);
    }
    url.setQuery(query);
    return url;
}

void DemoProvider::createSession()
{
    report("Google Maps · создание сессии…");
    QUrl url("https://tile.googleapis.com/v1/createSession");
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
            return report("Google Maps · ошибка сессии. Проверьте ключ и доступ к API");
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
    url.setQuery(QUrlQuery{{"key", key}, {"session", session},
        {"zoom", QString::number(int(view->zoomLevel()))},
        {"north", QString::number(north,'f',9)}, {"south", QString::number(south,'f',9)},
        {"west", QString::number(west,'f',9)}, {"east", QString::number(east,'f',9)}});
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
