#include "tilesources.h"
#include <QDomDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QUrlQuery>
#include <algorithm>
#include <cmath>

namespace qem {
namespace {
QList<QDomElement> xmlChildren(const QDomElement &parent, const QString &name)
{
    QList<QDomElement> result;
    for (auto e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement())
        if (e.localName() == name)
            result.append(e);
    return result;
}

QString field(const QDomElement &e, const QString &name)
{
    return xmlChildren(e, name).value(0).text().trimmed();
}

QString resolve(const QUrl &base, const QString &ref)
{
    auto endpoint = base.resolved(QUrl(ref));
    if (endpoint.scheme() != "https" && endpoint.scheme() != "http" &&
        !(base.isLocalFile() && endpoint.isLocalFile()))
        return {};
    return endpoint.toString().replace("%7B", "{").replace("%7D", "}");
}
}

void WmtsTileSource::loadCapabilities(const QUrl &url)
{
    auto endpoint = url;
    if (!url.isLocalFile() && !url.path().endsWith(".xml", Qt::CaseInsensitive)) {
        QUrlQuery q(url);
        for (auto pair : q.queryItems()) {
            const auto key = pair.first.toLower();
            if (key == "request" || key == "service" || key == "version")
                q.removeAllQueryItems(pair.first);
        }
        q.addQueryItem("SERVICE", "WMTS");
        q.addQueryItem("REQUEST", "GetCapabilities");
        q.addQueryItem("VERSION", "1.0.0");
        endpoint.setQuery(q);
    }
    auto *network = new QNetworkAccessManager(this);
    QNetworkRequest request(endpoint);
    request.setTransferTimeout(15000);
    auto *reply = network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, network, reply, id = ++revision] {
        network->deleteLater();
        if (id != revision)
            return;
        QString error;
        if (reply->error() != QNetworkReply::NoError)
            emit capabilitiesError(QStringLiteral("Cannot load WMTS GetCapabilities"));
        else if (!applyCapabilities(reply->readAll(), reply->url(), &error))
            emit capabilitiesError(error);
        else
            emit capabilitiesLoaded();
    });
}

bool WmtsTileSource::applyCapabilities(const QByteArray &xml, const QUrl &url, QString *error)
{
    auto fail = [&](QString message) {
        if (error)
            *error = message;
        return false;
    };
    QDomDocument doc;
    if (!doc.setContent(xml, QDomDocument::ParseOption::UseNamespaceProcessing))
        return fail("Invalid WMTS XML");
    const auto root = doc.documentElement();
    const auto contents = xmlChildren(root, "Contents").value(0);
    QDomElement selected;
    QString set;
    for (auto item : xmlChildren(contents, "Layer")) {
        if (!layer.isEmpty() && layer != field(item, "Identifier"))
            continue;
        for (auto link : xmlChildren(item, "TileMatrixSetLink")) {
            const auto id = field(link, "TileMatrixSet");
            if (!id.isEmpty() && (matrixSet.isEmpty() || matrixSet == id)) {
                selected = item;
                set = id;
                break;
            }
        }
        if (!selected.isNull())
            break;
    }
    if (selected.isNull())
        return fail("No matching WMTS layer and matrix set");
    QDomElement definition;
    for (auto item : xmlChildren(contents, "TileMatrixSet"))
        if (field(item, "Identifier") == set)
            definition = item;
    const auto code = field(definition, "SupportedCRS").toUpper();
    const auto epsg = QRegularExpression("EPSG.*[:/]([0-9]+)$").match(code);
    const auto name = code.endsWith("CRS84") ? QStringLiteral("OGC:CRS84")
                      : epsg.hasMatch() ? QStringLiteral("EPSG:") + epsg.captured(1) : QString();
    if (name.isEmpty())
        return fail("Unrecognized WMTS CRS");
    const bool latLon = name == "EPSG:4326";
    const double units = latLon || name == "OGC:CRS84" ? 111319.49079327358 : 1.;
    QVariantList levels;
    for (auto m : xmlChildren(definition, "TileMatrix")) {
        const auto corner = field(m, "TopLeftCorner").simplified().split(' ');
        bool a, b;
        const double x = corner.value(latLon ? 1 : 0).toDouble(&a);
        const double y = corner.value(latLon ? 0 : 1).toDouble(&b);
        const double r = field(m, "ScaleDenominator").toDouble() * .00028 / units;
        const auto id = field(m, "Identifier");
        const int tw = field(m, "TileWidth").toInt(), th = field(m, "TileHeight").toInt();
        const int nx = field(m, "MatrixWidth").toInt(), ny = field(m, "MatrixHeight").toInt();
        const TileMatrix grid{{x,y}, nx, ny, {tw,th}, r,r};
        if (!a || !b || id.isEmpty() || !grid.bounds({0,0}))
            return fail("Invalid WMTS matrix");
        levels.append(QVariantMap{{"id",id}, {"originX",x}, {"originY",y}, {"resolution",r},
                      {"columns",nx}, {"rows",ny}, {"tileWidth",tw}, {"tileHeight",th}});
    }
    if (levels.isEmpty())
        return fail("No WMTS matrices");
    std::sort(levels.begin(), levels.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("resolution").toDouble() > b.toMap().value("resolution").toDouble();
    });
    QString endpoint, tileFormat = field(selected, "Format");
    for (auto e : xmlChildren(selected, "ResourceURL")) {
        if (e.attribute("resourceType") != "tile")
            continue;
        endpoint = resolve(url, e.attribute("template"));
        tileFormat = e.attribute("format", tileFormat);
        if (tileFormat == format)
            break;
    }
    if (endpoint.isEmpty()) {
        for (auto ops : xmlChildren(root, "OperationsMetadata"))
            for (auto op : xmlChildren(ops, "Operation"))
                if (op.attribute("name") == "GetTile")
                    for (auto dcp : xmlChildren(op, "DCP"))
                        for (auto http : xmlChildren(dcp, "HTTP"))
                            for (auto get : xmlChildren(http, "Get")) {
                                const auto href = get.attributeNS("http://www.w3.org/1999/xlink", "href");
                                if (!href.isEmpty())
                                    endpoint = resolve(url, href);
                            }
    }
    if (endpoint.isEmpty() && !url.isLocalFile() && !url.path().endsWith(".xml", Qt::CaseInsensitive))
        endpoint = url.toString();
    if (endpoint.isEmpty())
        return fail("No WMTS GetTile endpoint");
    QString chosenStyle;
    for (auto item : xmlChildren(selected, "Style")) {
        if (chosenStyle.isEmpty() || item.attribute("isDefault") == "true")
            chosenStyle = field(item, "Identifier");
        if (style == field(item, "Identifier")) {
            chosenStyle = style;
            break;
        }
    }
    layer = field(selected, "Identifier");
    matrixSet = set;
    if (!chosenStyle.isEmpty())
        style = chosenStyle;
    if (!tileFormat.isEmpty())
        format = tileFormat;
    crs = name;
    matrices = levels;
    if (endpoint == urlTemplate())
        emit changed();
    else
        setUrlTemplate(endpoint);
    return true;
}
} // namespace qem
