#include "tilesources.h"
#include <QUrlQuery>
#include <QFile>
#include <sqlite3.h>
#include <memory>

namespace qem {

QUrl WmtsTileSource::tileUrl(int z, int x, int y) const
{
    const auto id = matrices.value(z).toMap().value("id", QString::number(z)).toString();
    const auto col = QString::number(x), row = QString::number(y);
    QString pattern = urlTemplate();
    if (pattern.contains("{TileMatrix}")) {
        return QUrl(pattern.replace("{TileMatrixSet}", QUrl::toPercentEncoding(matrixSet))
                           .replace("{TileMatrix}", QUrl::toPercentEncoding(id))
                           .replace("{TileCol}", col).replace("{TileRow}", row)
                           .replace("{Layer}", QUrl::toPercentEncoding(layer))
                           .replace("{Style}", QUrl::toPercentEncoding(style)));
    }
    QUrl url(pattern);
    QUrlQuery query(url);
    auto set = [&](const QString &key, const QString &value) {
        for (const auto &pair : query.queryItems())
            if (pair.first.compare(key, Qt::CaseInsensitive) == 0)
                query.removeAllQueryItems(pair.first);
        query.addQueryItem(key, value);
    };
    set("SERVICE", "WMTS");
    set("REQUEST", "GetTile");
    set("VERSION", "1.0.0");
    set("LAYER", layer);
    set("STYLE", style);
    set("FORMAT", format);
    set("TILEMATRIXSET", matrixSet);
    set("TILEMATRIX", id);
    set("TILEROW", row);
    set("TILECOL", col);
    url.setQuery(query);
    return url;
}

std::optional<TileMatrix> WmtsTileSource::matrix(int z) const
{
    const auto m = matrices.value(z).toMap();
    bool okX, okY;
    const double x = m.value("originX").toDouble(&okX);
    const double y = m.value("originY").toDouble(&okY);
    const double r = m.value("resolution").toDouble();
    TileMatrix grid{{x, y}, m.value("columns").toInt(), m.value("rows").toInt(),
                    {m.value("tileWidth", 256).toInt(), m.value("tileHeight", 256).toInt()},
                    r, m.value("resolutionY", r).toDouble()};
    if (!okX || !okY || !grid.bounds({0, 0}))
        return {};
    return grid;
}

XyzTileSource::Generator MbTilesSource::generator() const
{
    // One read-only connection per worker task, independent of QObject lifetime.
    return [path = QFile::encodeName(file.toLocalFile())](int z, int x, int y) -> QImage {
        if (path.isEmpty())
            return {};
        sqlite3 *raw = nullptr;
        const int status = sqlite3_open_v2(path.constData(), &raw, SQLITE_OPEN_READONLY, nullptr);
        std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
        if (status != SQLITE_OK)
            return {};
        sqlite3_stmt *stmt = nullptr;
        const char *sql = "SELECT tile_data FROM tiles WHERE zoom_level=? AND tile_column=? AND tile_row=?";
        if (sqlite3_prepare_v2(raw, sql, -1, &stmt, nullptr) != SQLITE_OK)
            return {};
        std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> guard(stmt, sqlite3_finalize);
        sqlite3_bind_int(stmt, 1, z);
        sqlite3_bind_int(stmt, 2, x);
        sqlite3_bind_int(stmt, 3, (1 << z) - 1 - y);
        if (sqlite3_step(stmt) != SQLITE_ROW)
            return {};
        const auto *data = static_cast<const uchar *>(sqlite3_column_blob(stmt, 0));
        return QImage::fromData(data, sqlite3_column_bytes(stmt, 0));
    };
}
} // namespace qem
