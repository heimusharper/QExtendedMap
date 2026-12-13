#include "../examples/providers.h"
#include "rasterwarp.h"
#include "geotiffsource.h"
#include "projprojection.h"
#include "tilesources.h"
#include <sqlite3.h>
#include <QUrlQuery>
#include <QTemporaryDir>
#include <algorithm>
#include "rastertilelayer.h"
#include "extendedmap.h"
#include "../examples/reliefsource.h"
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQmlExtensionPlugin>
#include <QQuickWindow>
#include <QTcpServer>
#include <QTcpSocket>
#include <QBuffer>
#include <QtTest>

Q_IMPORT_QML_PLUGIN(QExtendedMapPlugin)
using namespace qem;

class QuickTest : public QObject {
    Q_OBJECT
private slots:
    void googleSession_data()
    {
        QTest::addColumn<QByteArray>("apiKey");
        QTest::newRow("configured") << QByteArray("demo-only");
        QTest::newRow("missing") << QByteArray();
        QTest::newRow("blank") << QByteArray("   ");
    }

    void googleSession()
    {
        QFETCH(QByteArray, apiKey);
        class Stub : public QNetworkAccessManager {
        public:
            QList<QUrl> urls;
            QByteArray sessionBody;
            QNetworkReply *createRequest(Operation op, const QNetworkRequest &req, QIODevice *body) override
            {
                urls.append(req.url());
                const bool post = op == PostOperation && body;
                if (post)
                    sessionBody = body->readAll();
                const QByteArray json = post ? "{\"session\":\"local-test\",\"expiry\":\"4200000000\"}"
                                             : "{\"copyright\":\"Test attribution\"}";
                const QUrl data("data:application/json;base64," + json.toBase64());
                return QNetworkAccessManager::createRequest(GetOperation, QNetworkRequest(data), nullptr);
            }
        } stub;
        ExtendedMap map;
        map.setSize({256,256});
        map.setCenter({60,30});
        map.setZoomLevel(10);
        DemoProvider provider(&stub);
        if (apiKey.isNull())
            qunsetenv("GOOGLE_MAP_TILES_API_KEY");
        else
            qputenv("GOOGLE_MAP_TILES_API_KEY", apiKey);
        provider.select(1, &map);
        qunsetenv("GOOGLE_MAP_TILES_API_KEY");
        QTRY_COMPARE(provider.attribution(), "Test attribution");
        QCOMPARE(stub.urls.size(), 2);
        QCOMPARE(stub.urls[0].host(), "tile.googleapis.com");
        QCOMPARE(stub.urls[0].path(), "/v1/createSession");
        QVERIFY(stub.sessionBody.contains("roadmap"));
        QVERIFY(stub.sessionBody.contains(R"("language":"en")"));
        QVERIFY(stub.urls[1].path().endsWith("/viewport"));
        const QUrlQuery viewport(stub.urls[1]);
        QCOMPARE(viewport.queryItemValue("zoom"), "10");
        QVERIFY(viewport.queryItemValue("north").toDouble() > 60);
        QVERIFY(viewport.queryItemValue("south").toDouble() < 60);
        const auto tile = provider.tileUrl(10,597,297);
        QCOMPARE(tile.path(), "/v1/2dtiles/10/597/297");
        for (auto url : {stub.urls.at(0), stub.urls.at(1), tile}) {
            QCOMPARE(QUrlQuery(url).hasQueryItem("key"), !apiKey.trimmed().isEmpty());
            QCOMPARE(QUrlQuery(url).queryItemValue("key"), QString::fromUtf8(apiKey.trimmed()));
        }
        QCOMPARE(QUrlQuery(tile).queryItemValue("session"), "local-test");
        QVERIFY(!provider.diskCacheEnabled && !provider.memoryCacheEnabled);
        map.pan(30,0);
        QTRY_COMPARE(stub.urls.size(), 3);
        provider.select(0, &map);
        QVERIFY(provider.urlTemplate().isEmpty());
    }

    void capabilities()
    {
        const QString path = QFINDTESTDATA("Capabilities.xml");
        const QDir dir = QFileInfo(path).dir();
        WmtsTileSource source;
        QSignalSpy loaded(&source, &WmtsTileSource::capabilitiesLoaded);
        QSignalSpy errors(&source, &WmtsTileSource::capabilitiesError);
        source.loadCapabilities(QUrl::fromLocalFile(path));
        QTRY_VERIFY(!loaded.isEmpty() || !errors.isEmpty());
        QVERIFY(errors.isEmpty());
        QCOMPARE(source.layer, "world");
        QCOMPARE(source.matrixSet, "geo");
        QCOMPARE(source.crs, "EPSG:4326");
        QVERIFY(source.matrix(0));
        QCOMPARE(source.matrix(0)->origin, QPointF(-180,90));
        QVERIFY(std::abs(source.matrix(0)->resolutionX - 180./256) < 1e-8);
        QCOMPARE(source.tileUrl(0,1,0).toLocalFile(), dir.filePath("tiles/start/0/1.png"));
        QString error;
        QVERIFY(!source.applyCapabilities("<invalid/>", {}, &error));
        QCOMPARE(source.matrixSet, "geo");
    }

    void parentFallback_data()
    {
        QTest::addColumn<double>("tilt");
        QTest::newRow("flat") << 0.;
        QTest::newRow("perspective") << 20.;
    }

    void parentFallback()
    {
        QFETCH(double, tilt);
        class Delayed : public XyzTileSource {
        public:
            Generator generator() const override {
                return [](int z, int, int) {
                    if (z)
                        QThread::msleep(350);
                    QImage image(256,256,QImage::Format_RGB32);
                    image.fill(z ? Qt::blue : Qt::red);
                    return image;
                };
            }
        } source;
        QQuickWindow window;
        window.resize(80, 80);
        ExtendedMap map(window.contentItem());
        map.setSize(window.size());
        map.setCenter({50,70});
        map.setTilt(tilt);
        map.setZoomLevel(0);
        map.setSource(&source);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(window.grabWindow().pixelColor(40,40), QColor(Qt::red));
        map.setZoomLevel(1);
        QTest::qWait(50);
        QCOMPARE(window.grabWindow().pixelColor(40,40), QColor(Qt::red));
        QTRY_COMPARE(window.grabWindow().pixelColor(40,40), QColor(Qt::blue));
        QVERIFY(map.baseLayer()->tileCount() >= 1);
    }

    void coldParentFallback_data()
    {
        QTest::addColumn<double>("bearing");
        QTest::newRow("flat") << 0.;
        QTest::newRow("rotated") << 22.;
    }

    void coldParentFallback()
    {
        QFETCH(double, bearing);
        class Sparse : public XyzTileSource {
        public:
            std::shared_ptr<std::atomic_int> parents = std::make_shared<std::atomic_int>(0);
            Generator generator() const override
            {
                return [count = parents](int z, int x, int y) {
                    if (z == 0) {
                        ++*count;
                        QImage parent(2, 2, QImage::Format_RGB32);
                        parent.setPixelColor(0, 0, Qt::red);
                        parent.setPixelColor(1, 0, Qt::green);
                        parent.setPixelColor(0, 1, Qt::yellow);
                        parent.setPixelColor(1, 1, Qt::magenta);
                        return parent;
                    }
                    if (x == 1 && y == 1)
                        return QImage();
                    QThread::msleep(600);
                    QImage image(32, 32, QImage::Format_RGB32);
                    image.fill(Qt::blue);
                    return image;
                };
            }
        } source;
        source.memoryCacheEnabled = false;
        QQuickWindow window;
        window.resize(100, 100);
        ExtendedMap map(window.contentItem());
        map.setSize(window.size());
        map.setCenter({0, 0});
        map.setZoomLevel(1);
        map.setBearing(bearing);
        map.setSource(&source);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(window.grabWindow().pixelColor(25, 25), QColor(Qt::red));
        const auto preview = window.grabWindow();
        QCOMPARE(preview.pixelColor(75, 25), QColor(Qt::green));
        QCOMPARE(preview.pixelColor(25, 75), QColor(Qt::yellow));
        QCOMPARE(preview.pixelColor(75, 75), QColor(Qt::magenta));
        QTRY_COMPARE(window.grabWindow().pixelColor(25, 25), QColor(Qt::blue));
        QCOMPARE(window.grabWindow().pixelColor(75, 75), QColor(Qt::magenta));
        QCOMPARE(source.parents->load(), 1);
    }

    void bufferedPan_data()
    {
        QTest::addColumn<double>("bearing");
        QTest::newRow("flat") << 0.;
        QTest::newRow("rotated") << 37.;
    }

    void bufferedPan()
    {
        QFETCH(double, bearing);
        class CountingSource : public XyzTileSource {
        public:
            std::shared_ptr<std::atomic_int> calls = std::make_shared<std::atomic_int>(0);
            Generator generator() const override
            {
                return [counter = calls](int, int x, int y) {
                    if (x == 4 && y == 3)
                        ++*counter;
                    QImage image(256, 256, QImage::Format_RGB32);
                    image.fill(Qt::blue);
                    return image;
                };
            }
        } source;
        source.memoryCacheEnabled = false;
        source.parentFallback = false;
        QQuickWindow window;
        window.resize(80, 80);
        ExtendedMap map(window.contentItem());
        map.setSize(window.size());
        map.setZoomLevel(3);
        map.setCenter({21.943, 22.5}); // Middle of tile 3/4/3.
        map.setBearing(bearing);
        map.setSource(&source);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(window.grabWindow().pixelColor(40, 40), QColor(Qt::blue));
        QCOMPARE(source.calls->load(), 1);
        if (bearing == 0.)
            QCOMPARE(map.baseLayer()->tileCount(), 9);
        else
            QVERIFY(map.baseLayer()->tileCount() >= 9);
        QSignalSpy plans(map.baseLayer(), &RasterTileLayer::statisticsChanged);
        for (int i = 0; i < 4; ++i) {
            plans.clear();
            map.pan(4, -2);
            QTRY_VERIFY(!plans.isEmpty());
            QCOMPARE(window.grabWindow().pixelColor(40, 40), QColor(Qt::blue));
            QCOMPARE(source.calls->load(), 1);
        }
    }

    void onlineConfiguration()
    {
        DemoProvider provider;
        ExtendedMap map;
        qputenv("YANDEX_TILES_API_KEY", "demo-only");
        provider.select(2, &map);
        const auto tile = provider.tileUrl(10,597,298);
        QCOMPARE(tile.host(), "tiles.api-maps.yandex.ru");
        QCOMPARE(QUrlQuery(tile).queryItemValue("apikey"), "demo-only");
        QCOMPARE(QUrlQuery(tile).queryItemValue("lang"), "en_US");
        QCOMPARE(QUrlQuery(tile).queryItemValue("projection"), "wgs84_mercator");
        QCOMPARE(provider.projection(), XyzTileSource::EllipsoidalMercator);
        QVERIFY(!provider.diskCacheEnabled && !provider.memoryCacheEnabled);
        provider.select(3, &map);
        QCOMPARE(QUrlQuery(provider.tileUrl(0,0,0)).queryItemValue("projection"), "web_mercator");
        qunsetenv("YANDEX_TILES_API_KEY");
        for (int choice : {2, 3}) {
            provider.select(choice, &map);
            QVERIFY(provider.status().isEmpty());
            QVERIFY(!QUrlQuery(provider.tileUrl(10,597,298)).hasQueryItem("apikey"));
        }
        provider.select(5, &map);
        QCOMPARE(provider.tileUrl(10,597,297), QUrl("https://tile.openstreetmap.org/10/597/297.png"));
        QVERIFY(provider.diskCacheEnabled);
    }

    void publicLayers()
    {
        DemoProvider provider;
        ExtendedMap map;
        const QStringList paths = {
            "tile.openstreetmap.org/10/597/297.png",
            "a.tile.opentopomap.org/10/597/297.png",
            "tiles.maps.eox.at/wmts/1.0.0/s2cloudless-2020_3857/default/g/10/297/597.jpg",
            "gibs.earthdata.nasa.gov/wmts/epsg3857/best/MODIS_Terra_CorrectedReflectance_TrueColor/default/2024-06-15/GoogleMapsCompatible_Level9/9/148/298.jpg",
            "tiles.openrailwaymap.org/standard/10/597/297.png",
            "tiles.openseamap.org/seamark/10/597/297.png",
            "tile.openstreetmap.de/10/597/297.png",
            "gibs.earthdata.nasa.gov/wmts/epsg4326/best/MODIS_Terra_CorrectedReflectance_TrueColor/default/2024-06-15/250m/8/26/186.jpg"
        };
        QCOMPARE(provider.publicNames().size(), ProjProjection::available ? 8 : 7);
        QNetworkAccessManager network;
        for (int i = 0; i < provider.publicNames().size(); ++i) {
            provider.select(5+i, &map);
            QVERIFY(!provider.credit().isEmpty());
            QVERIFY(provider.diskCacheEnabled);
            const int z = qMin(10, provider.maximumZoomLevel());
            const bool geographic = i == 7;
            const auto url = geographic ? provider.tileUrl(z, 186, 26)
                                        : provider.tileUrl(z, 597 >> (10-z), 297 >> (10-z));
            QCOMPARE(url.toString(), "https://" + paths.at(i));
            if (geographic) {
                QCOMPARE(provider.crs, "EPSG:4326");
                const auto grid = provider.matrix(z);
                QVERIFY(grid);
                QCOMPARE(grid->columns, 320);
                QCOMPARE(grid->rows, 160);
                QVERIFY(grid->bounds({186, 26})->contains(QPointF(30,60)));
            }
            if (qEnvironmentVariableIntValue("QEM_TEST_PUBLIC_TILES") == 1) {
                QNetworkRequest req(url);
                req.setRawHeader("User-Agent", "QExtendedMap/0.7 (+https://github.com/heimusharper/QExtendedMap)");
                req.setTransferTimeout(10000);
                auto *reply = network.get(req);
                QTRY_VERIFY_WITH_TIMEOUT(reply->isFinished(), 12000);
                QVERIFY2(!reply->error(), qPrintable(url.host() + " " + reply->errorString()));
                const auto image = QImage::fromData(reply->readAll());
                qInfo() << url.host() << image.size();
                QVERIFY(image.size() == QSize(512,512) || image.size() == QSize(256,256));
                reply->deleteLater();
            }
        }
        provider.select(5, &map);
        QVERIFY(provider.crs.isEmpty() && provider.matrices.isEmpty());
        QCOMPARE(provider.maximumZoomLevel(), 19);
    }

    void meshCoverage()
    {
        const double half = *Mercator(Mercator::Model::Web).horizontalPeriod() / 2;
        const double res = half * 2 / (256 * 1024);
        const TileMatrix grid{{-half, half}, 1024, 1024, {256,256}, res, res};
        WarpInput input{{{60,179.99}, {360,240}, 10.25, 29, 0}, {}, {},
                        Mercator::Model::Web, Mercator::Model::Ellipsoidal,
                        half/128, 10, grid, true};
        const std::atomic_bool cancelled{false};
        input.buffer = {256,256};
        int flat = 0;
        for (double tilt : {0., 42., 60.}) {
            input.camera.tilt = tilt;
            const auto plan = WarpPlan::build(input, cancelled);
            QVERIFY(plan.error.isEmpty());
            QHash<QString,QImage> images;
            QImage image(256,256,QImage::Format_RGB32);
            image.fill(Qt::green);
            int count = 0;
            bool west = false, east = false;
            for (int i = 0; i < plan.requests.size(); ++i) {
                const auto &r = plan.requests[i];
                west |= r.x == 0;
                east |= r.x == 1023;
                images.insert(r.key, image);
                count += plan.triangles[i].size()/3;
            }
            QVERIFY(west && east);
            if (!tilt)
                flat = count;
            else
                QVERIFY(count > flat);
            const auto frame = plan.render(images);
            QCOMPARE(frame.offset().x(), -256);
            QCOMPARE(frame.width(), 360 + 512);
            if (!tilt)
                QCOMPARE(frame.offset().y(), -256);
            QCOMPARE(frame.height() + frame.offset().y(), 240 + 256);
            for (int y = 0; y < frame.height(); ++y)
                for (int x = 0; x < frame.width(); ++x)
                    QVERIFY2(frame.pixel(x,y) == qRgb(0,255,0),
                             qPrintable(QString("tilt %1, pixel %2,%3").arg(tilt).arg(x).arg(y)));
        }
    }

    void tiltedNavigation()
    {
        QQuickWindow window;
        window.resize(400, 300);
        ReliefSource ell;
        ell.setProjection(XyzTileSource::EllipsoidalMercator);
        ExtendedMap map(window.contentItem());
        map.setSize(window.size());
        map.setSource(&ell);
        map.setProjection(XyzTileSource::WebMercator);
        map.setCenter({60,30});
        map.setZoomLevel(10);
        map.setBearing(-330);
        map.setTilt(90);
        QCOMPARE(map.bearing(), 30.);
        QCOMPARE(map.tilt(), 60.);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(window.grabWindow().pixelColor(200,150), QColor("#d64a2f"));
        const QPoint start(145, 120), end(167, 135);
        const auto anchor = map.toCoordinate(start);
        QTest::mousePress(&window, Qt::LeftButton, {}, start);
        QTest::mouseMove(&window, end);
        QTest::mouseRelease(&window, Qt::LeftButton, {}, end);
        QVERIFY((map.fromCoordinate(anchor) - end).manhattanLength() < 1e-6);
        map.zoomAt(end, 10.5);
        QVERIFY((map.fromCoordinate(anchor) - end).manhattanLength() < 1e-6);
        QTest::mousePress(&window, Qt::RightButton, {}, start);
        QTest::mouseMove(&window, end);
        QTest::mouseRelease(&window, Qt::RightButton, {}, end);
        QVERIFY(map.bearing() > 30 && map.tilt() < 60);
        const auto dot = map.fromCoordinate({60,30}).toPoint();
        QVERIFY(window.contentItem()->boundingRect().contains(dot));
        QTRY_COMPARE(window.grabWindow().pixelColor(dot), QColor("#d64a2f"));

        // The original center may leave the viewport. The grabbed point must stay anchored.
        map.setTilt(60);
        const QPoint far(125, 80), moved(146, 115);
        const auto grabbed = map.toCoordinate(far);
        QTest::mousePress(&window, Qt::LeftButton, {}, far);
        QTest::mouseMove(&window, moved);
        QTest::mouseRelease(&window, Qt::LeftButton, {}, moved);
        map.zoomAt(moved, 11);
        QVERIFY((map.fromCoordinate(grabbed) - moved).manhattanLength() < 1e-6);
    }

    void geoTiff()
    {
        GeoTiffSource source;
        if (!source.supported())
            QSKIP("GeoTIFF disabled");
        QQuickWindow window;
        window.setColor(Qt::magenta);
        window.resize(400, 360);
        ExtendedMap map(window.contentItem());
        map.setSize(window.size());
        map.setSource(&source);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto local = dir.filePath("local.tif");
        QVERIFY(QFile::copy(":/examples/RGB.byte.tif", local));
        source.setFile(QUrl::fromLocalFile(local));
        QTRY_VERIFY(source.ready() || !source.errorString().isEmpty());
        QVERIFY2(source.ready(), qPrintable(source.errorString()));
        QCOMPARE(source.crs(), "EPSG:32618");
        QCOMPARE(source.rasterSize(), QSize(791,718));
        const auto inverse = source.projectedToPixel();
        QVERIFY(inverse.map(QPointF(101985,2826915)).manhattanLength() < 1e-6);
        QVERIFY((inverse.map(QPointF(339315,2611485))-QPointF(791,718)).manhattanLength() < 1e-6);
        QVERIFY(std::abs(source.center().latitude()-24.56158) < .00002);
        QVERIFY(std::abs(source.center().longitude()+77.75791) < .00002);
        auto tile = source.generator()(0,0,0);
        QCOMPARE(tile.pixelColor(0,0).alpha(), 0);
        QCOMPARE(tile.pixelColor(395,359).alpha(), 255);
        QVERIFY(source.fitToMap(&map));
        QCOMPARE(map.center(), source.center());
        QTRY_VERIFY(window.grabWindow().pixelColor(200,180) != QColor(Qt::magenta));
        QCOMPARE(window.grabWindow().pixelColor(2,2), QColor(Qt::magenta));
        map.setBearing(29);
        map.setProjection(XyzTileSource::EllipsoidalMercator);
        map.pan(16, 8);
        QTRY_VERIFY(window.grabWindow().pixelColor(184,172) != QColor(Qt::magenta));
        source.setFile(QUrl("qrc:/examples/no-such-file.tif"));
        QTRY_VERIFY(!source.errorString().isEmpty());
        QVERIFY(!source.ready());
        QTRY_COMPARE(window.grabWindow().pixelColor(200,180), QColor(Qt::magenta));
        source.setFile(QUrl("qrc:/examples/RGB.byte.tif"));
        source.setFile({});
        QVERIFY(!source.ready() && source.errorString().isEmpty());
    }

    void mbtiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath("local.mbtiles");
        sqlite3 *db = nullptr;
        QCOMPARE(sqlite3_open(QFile::encodeName(file), &db), SQLITE_OK);
        QImage tile(256, 256, QImage::Format_RGB32);
        tile.fill(Qt::green);
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        QVERIFY(tile.save(&buffer, "PNG"));
        // z1, x1, north row: XYZ row 0 is stored in TMS row 1.
        const QByteArray sql = "CREATE TABLE tiles(zoom_level,tile_column,tile_row,tile_data);"
            "INSERT INTO tiles VALUES(1,1,1,x'" + buffer.data().toHex() + "');";
        QCOMPARE(sqlite3_exec(db, sql, nullptr, nullptr, nullptr), SQLITE_OK);
        QCOMPARE(sqlite3_close(db), SQLITE_OK);
        MbTilesSource archive;
        archive.setProperty("file", QUrl::fromLocalFile(file));
        QQuickWindow window;
        window.resize(32, 32);
        ExtendedMap map(window.contentItem());
        map.setSize(window.size());
        map.setCenter({60, 30});
        map.setZoomLevel(1);
        map.setSource(&archive);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(window.grabWindow().pixelColor(16, 16), QColor(Qt::green));
        QSignalSpy errors(&map, &ExtendedMap::tileError);
        const auto missing = dir.filePath("missing.mbtiles");
        archive.setProperty("file", QUrl::fromLocalFile(missing));
        QTRY_VERIFY(!errors.isEmpty());
        QVERIFY(!QFile::exists(missing));
    }

    void wmts()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl("qrc:/tests/Sources.qml"));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QQuickWindow window;
        window.resize(40, 40);
        std::unique_ptr<QObject> object(component.create());
        auto *map = qobject_cast<ExtendedMap *>(object.get());
        QVERIFY(map && map->findChild<MbTilesSource *>("archive"));
        auto *source = qobject_cast<WmtsTileSource *>(map->source());
        QVERIFY(source && source->matrix(0));
        source->setUrlTemplate("https://example.org/wmts?request=GetCapabilities&lang=ru");
        QUrlQuery query(source->tileUrl(0, 1, 0));
        QCOMPARE(query.queryItemValue("REQUEST"), "GetTile");
        QCOMPARE(query.queryItemValue("TILEMATRIX"), "level-A");
        QCOMPARE(query.queryItemValue("TILEMATRIXSET"), "geographic");
        QCOMPARE(query.queryItemValue("TILECOL"), "1");
        QCOMPARE(query.queryItemValue("TILEROW"), "0");
        QCOMPARE(query.queryItemValue("lang"), "ru");
#ifdef QEM_PROJ
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QImage tile(256, 256, QImage::Format_RGB32);
        tile.fill(Qt::yellow);
        // EPSG:4326 top-left (0,90) in the eastern tile.
        for (int j = 40; j < 46; ++j)
            for (int i = 40; i < 46; ++i)
                tile.setPixelColor(i, j, Qt::red);
        QVERIFY(tile.save(dir.filePath("level-A_1_0.png")));
        source->setUrlTemplate(QUrl::fromLocalFile(dir.path()).toString()
                               + "/{TileMatrix}_{TileCol}_{TileRow}.png");
        map->setParentItem(window.contentItem());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(window.grabWindow().pixelColor(20, 20), QColor(Qt::red));
        QCOMPARE(window.grabWindow().pixelColor(30, 20), QColor(Qt::yellow));
        map->setCrs("EPSG:32636");
        map->setBaseResolution(78000);
        QTRY_COMPARE(window.grabWindow().pixelColor(20, 20), QColor(Qt::red));
        QVERIFY(map->toCoordinate({20, 20}).distanceTo({60, 30}) < .01);
        map->pan(6, 0);
        QTRY_COMPARE(window.grabWindow().pixelColor(14, 20), QColor(Qt::red));
        QTRY_COMPARE(window.grabWindow().pixelColor(38, 20), QColor(Qt::yellow));
        QSignalSpy error(map, &ExtendedMap::crsError);
        map->setCrs("EPSG:99999999");
        QCOMPARE(error.size(), 1);
        QCOMPARE(map->crs(), "EPSG:32636");
#endif
    }

    void latitudeRegistration()
    {
        // Independent, precomputed global XYZ pixel rows at zoom 10.
        struct Sample { double latitude, web, ellipsoid; QRgb color; };
        const QList<Sample> samples{
            {0, 131072, 131072, 0xfffc4151},
            {60, 76126.52345, 76368.81009, 0xffc357b2},
            {80, 29428.12762, 29703.78169, 0xff235bbb},
            {-80, 232715.87238, 232440.21831, 0xff578a59}
        };
        class Bands : public XyzTileSource {
        public:
            QList<Sample> rows;
            Generator generator() const override
            {
                return [rows = rows, ell = projection() == EllipsoidalMercator](int z, int, int y) {
                    QImage image(256, 256, QImage::Format_RGB32);
                    image.fill(Qt::black);
                    if (z == 10) {
                        for (const auto &row : rows) {
                            const int local = qRound(ell ? row.ellipsoid : row.web) - y * 256;
                            for (int j = qMax(0, local - 2); j < qMin(256, local + 2); ++j)
                                std::fill_n(reinterpret_cast<QRgb *>(image.scanLine(j)), 256, row.color);
                        }
                    }
                    return image;
                };
            }
        } bands;
        bands.rows = samples;
        QQuickWindow window;
        window.resize(80, 80);
        ExtendedMap map(window.contentItem());
        map.setSize(window.size());
        map.setZoomLevel(10);
        RasterTileLayer layer(&map);
        layer.setSource(&bands);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        for (auto target : {XyzTileSource::WebMercator, XyzTileSource::EllipsoidalMercator}) {
            map.setProjection(target);
            bands.setProjection(target == XyzTileSource::WebMercator
                                ? XyzTileSource::EllipsoidalMercator : XyzTileSource::WebMercator);
            for (const auto &row : samples) {
                map.setCenter({row.latitude, 179.99});
                QTRY_COMPARE(window.grabWindow().pixel(40, 40), row.color);
                QTRY_COMPARE(window.grabWindow().pixel(64, 40), row.color);
                QCOMPARE(window.grabWindow().pixelColor(40, 45), QColor(Qt::black));
            }
        }
    }

    void rasterLayers()
    {
        class Solid : public XyzTileSource {
        public:
            Generator generator() const override
            {
                return [](int, int, int) {
                    QImage image(256, 256, QImage::Format_RGB32);
                    image.fill(Qt::blue);
                    return image;
                };
            }
        };
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl("qrc:/tests/Layers.qml"));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QQuickWindow window;
        window.resize(256, 256);
        Solid blue;
        ReliefSource relief;
        relief.setProjection(XyzTileSource::EllipsoidalMercator);
        std::unique_ptr<QObject> object(component.create());
        auto *map = qobject_cast<ExtendedMap *>(object.get());
        QVERIFY(map);
        map->setParentItem(window.contentItem());
        auto *layer = map->findChild<RasterTileLayer *>("upper");
        QVERIFY(layer);
        map->setSource(&blue);
        layer->setSource(&relief);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto pixel = [&](int x, int y) { return window.grabWindow().pixelColor(x, y); };
        const QColor red("#d64a2f");
        QTRY_VERIFY(std::abs(pixel(128, 128).red() - 107) <= 2 &&
                    std::abs(pixel(128, 128).blue() - 151) <= 2);
        layer->setVisible(false);
        QTRY_COMPARE(pixel(128, 128), QColor(Qt::blue));
        layer->setOpacity(1);
        layer->setVisible(true);
        QTRY_COMPARE(pixel(128, 128), red);
        map->setZoomLevel(10.5);
        map->pan(32, -40);
        QTRY_COMPARE(pixel(96, 168), red);
        map->setProjection(XyzTileSource::EllipsoidalMercator);
        relief.setProjection(XyzTileSource::WebMercator);
        QTRY_COMPARE(pixel(96, 168), red);
        layer->setSource(nullptr);
        QTRY_COMPARE(pixel(96, 168), QColor(Qt::blue));
        map->setSource(&relief);
        QCOMPARE(map->mapProjection(), XyzTileSource::EllipsoidalMercator);
        QTRY_COMPARE(pixel(96, 168), red);
        map->resetProjection();
        QCOMPARE(map->mapProjection(), XyzTileSource::WebMercator);
        QTRY_COMPARE(pixel(96, 168), red);
    }

    void worldStrips()
    {
        class Gradient : public XyzTileSource {
        public:
            Generator generator() const override
            {
                return [](int, int, int) {
                    QImage image(256, 256, QImage::Format_RGB32);
                    for (int row = 0; row < 256; ++row)
                        std::fill_n(reinterpret_cast<QRgb *>(image.scanLine(row)), 256, qRgb(row, 0, 0));
                    return image;
                };
            }
        } source;
        QQuickWindow window;
        window.resize(512, 252);
        ExtendedMap map(window.contentItem());
        map.setSize(window.size());
        map.setZoomLevel(0);
        map.setProjection(XyzTileSource::EllipsoidalMercator);
        map.setSource(&source);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(window.grabWindow().pixelColor(128, 128).green(), 0);
        const auto frame = window.grabWindow();
        for (int y = 0; y < 252; ++y) {
            for (int x : {12, 255, 256, 500}) {
                const auto color = frame.pixelColor(x, y);
                QCOMPARE(color.green(), 0);
                QVERIFY(std::abs(color.red() - (y + 2)) <= 2);
            }
        }
    }

    void overlays()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl("qrc:/tests/Overlays.qml"));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QQuickWindow window;
        window.resize(500, 400);
        std::unique_ptr<QObject> object(component.create());
        auto *map = qobject_cast<ExtendedMap *>(object.get());
        QVERIFY(map);
        map->setParentItem(window.contentItem());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *marker = map->findChild<QQuickItem *>("marker");
        auto *circle = map->findChild<QQuickItem *>("circle");
        auto *route = map->findChild<QQuickItem *>("route");
        auto *area = map->findChild<QQuickItem *>("area");
        QVERIFY(marker && circle && route && area);
        auto pixel = [&](QGeoCoordinate geo) {
            return window.grabWindow().pixelColor(map->fromCoordinate(geo).toPoint());
        };
        const QGeoCoordinate reference(60, 30);
        for (auto crs : {XyzTileSource::WebMercator, XyzTileSource::EllipsoidalMercator}) {
            map->source()->setProjection(crs);
            QTRY_COMPARE(pixel({60.2, 29.5}), QColor(Qt::red));
            QTRY_VERIFY((marker->position() + QPointF(5, 9) -
                         map->fromCoordinate({60.2, 29.5})).manhattanLength() < 1e-6);
            QTRY_COMPARE(pixel({59.8, 30}), QColor(Qt::blue));
            QTRY_COMPARE(pixel({60.2, 30.5}), QColor(Qt::magenta));
            QTRY_COMPARE(pixel(reference.atDistanceAndAzimuth(10500, 90)), QColor(Qt::cyan));
            QTRY_COMPARE(pixel(reference.atDistanceAndAzimuth(13500, 90)), window.color());
        }
        map->setBearing(22);
        map->setTilt(35);
        map->setZoomLevel(8.5);
        map->pan(20, -14);
        QTRY_COMPARE(pixel({60.2, 29.5}), QColor(Qt::red));
        QTRY_COMPARE(pixel({60.2, 30.5}), QColor(Qt::magenta));
        QTRY_COMPARE(pixel({59.8, 30}), QColor(Qt::blue));
        QTRY_COMPARE(pixel(reference.atDistanceAndAzimuth(10500, 90)), QColor(Qt::cyan));
        QVERIFY(circle->setProperty("radius", 0.));
        QVERIFY(area->setProperty("path", QVariant::fromValue(QList<QGeoCoordinate>{})));
        QVERIFY(marker->setProperty("coordinate", QVariant::fromValue(QGeoCoordinate{})));
        QTRY_COMPARE(pixel(reference), window.color());
        QTRY_COMPARE(pixel({60.2, 30.5}), window.color());
        QTRY_COMPARE(pixel({60.2, 29.5}), window.color());

        map->setBearing(0);
        map->setTilt(0);
        map->setZoomLevel(3);
        map->setCenter({0, 0});
        const QList<QGeoCoordinate> crossing{{0, 179}, {0, -179}};
        QVERIFY(route->setProperty("path", QVariant::fromValue(crossing)));
        QTRY_COMPARE(route->width(), 0.);
        QTRY_COMPARE(pixel({0, 0}), window.color());
        map->setCenter({0, 180});
        QTRY_COMPARE(pixel({0, 180}), QColor(Qt::blue));
        QVERIFY(route->width() < 25);
        const QList<QGeoCoordinate> polygon{{2, 179}, {2, -179}, {-2, -179}, {-2, 179}};
        QVERIFY(area->setProperty("path", QVariant::fromValue(polygon)));
        QTRY_COMPARE(pixel({0, 180}), QColor(Qt::magenta));
        QVERIFY(area->width() < 25);
    }

    void declarativeSource()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl("qrc:/tests/Source.qml"));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> object(component.create());
        auto *map = qobject_cast<ExtendedMap *>(object.get());
        QVERIFY(map && map->source());
        QCOMPARE(map->source()->projection(), XyzTileSource::EllipsoidalMercator);
        QCOMPARE(map->center(), QGeoCoordinate(60, 30));
        QCOMPARE(map->source()->tileUrl(10, 597, 298),
                 QUrl("https://tiles.example.org/10/597/298.png"));
    }

    void interaction()
    {
        qmlRegisterType<DemoProvider>("MapDemo", 1, 0, "DemoProvider");
        ReliefSource web, ell;
        // Opacity comparisons need stable colors, independent of preview timing.
        web.parentFallback = ell.parentFallback = false;
        ell.setProjection(XyzTileSource::EllipsoidalMercator);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("projAvailable", qem::ProjProjection::available);
        engine.rootContext()->setContextProperty("webSource", &web);
        engine.rootContext()->setContextProperty("ellipsoidSource", &ell);
        engine.load(QUrl("qrc:/examples/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        QCOMPARE(window->findChildren<ExtendedMap *>().size(), 1);
        auto *map = window->findChild<ExtendedMap *>("map");
        QVERIFY(map);
        auto *a = map->findChild<RasterTileLayer *>("rasterA");
        auto *b = map->findChild<RasterTileLayer *>("rasterB");
        auto *fadeA = window->findChild<QQuickItem *>("fadeA");
        auto *fadeB = window->findChild<QQuickItem *>("fadeB");
        auto *swap = window->findChild<QQuickItem *>("swap");
        QVERIFY(a && b && fadeA && fadeB && swap);
        QVERIFY(a->z() < b->z());
        QCOMPARE(map->center(), QGeoCoordinate(60, 30));
        const auto center = map->mapToScene(map->boundingRect().center()).toPoint();
        QTRY_COMPARE(window->grabWindow().pixelColor(center), QColor("#d64a2f"));
        QCOMPARE(a->opacity(), 1.);
        QCOMPARE(b->opacity(), 1.);
        // Wait for both images, then prove stacking by sampling the same map pixel.
        const auto pixel = [&] { return window->grabWindow().pixelColor(center + QPoint(40, 35)); };
        fadeB->setProperty("value", 0.);
        QTRY_VERIFY(!b->isVisible());
        const auto lower = pixel();
        fadeB->setProperty("value", 1.);
        QTRY_VERIFY(pixel() != lower);
        const auto upper = pixel();
        QTest::mouseClick(window, Qt::LeftButton, {}, swap->mapToScene(swap->boundingRect().center()).toPoint());
        QTRY_VERIFY(a->z() > b->z());
        QTRY_COMPARE(pixel(), lower);
        const QPoint handle = fadeA->mapToScene({fadeA->width()/2, 34}).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, {}, handle);
        QTRY_VERIFY(std::abs(a->opacity() - .5) < .02);
        QCOMPARE(b->opacity(), 1.);
        QTRY_VERIFY(pixel() != upper && pixel() != lower);
        fadeA->setProperty("value", 0.);
        QTRY_COMPARE(pixel(), upper);
        fadeA->setProperty("value", 1.);
        fadeB->setProperty("value", .5);
        fadeA->setProperty("value", 0.);
        QVERIFY(!a->isVisible());
        QCOMPARE(b->opacity(), .5);
        fadeA->setProperty("value", 1.);
        QCOMPARE(b->opacity(), .5);
        auto *selector = window->findChild<QQuickItem *>("providerB");
        QVERIFY(selector);
        for (auto *name : {"providerA", "providerB"}) {
            auto *combo = window->findChild<QQuickItem *>(name);
            QVERIFY(combo);
            QCOMPARE(combo->property("count").toInt(), (ProjProjection::available ? 13 : 12) + int(GeoTiffSource().supported()));
        }
        fadeB->setProperty("value", 0.);
        selector->setProperty("currentIndex", 5);
        QVERIFY(QMetaObject::invokeMethod(selector, "activated", Q_ARG(int, 5)));
        auto *online = qobject_cast<DemoProvider *>(b->source());
        QVERIFY(online && online->status().isEmpty());
        QCOMPARE(online->tileUrl(0,0,0).host(), "tile.openstreetmap.org");
        auto *credit = window->findChild<QQuickItem *>("osmCredit");
        QVERIFY(credit && !credit->isVisible());
        fadeB->setProperty("value", 1.);
        QVERIFY(credit->isVisible());
        selector->setProperty("currentIndex", 0);
        QVERIFY(QMetaObject::invokeMethod(selector, "activated", Q_ARG(int, 0)));
        QCOMPARE(b->source(), &ell);
        QVERIFY(!credit->isVisible());
        const QPoint start(300, 240);
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        QTest::mouseMove(window, start + QPoint(40, 20));
        QTest::mouseRelease(window, Qt::LeftButton, {}, start + QPoint(40, 20));
        QVERIFY(map->center().longitude() < 30);
        const QPointF local(145, 196);
        const auto anchor = map->toCoordinate(local);
        const auto pos = map->mapToScene(local);
        QWheelEvent wheel(pos, window->mapToGlobal(pos), {}, {0, 60}, Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QCOMPARE(map->zoomLevel(), 10.5);
        QVERIFY((map->fromCoordinate(anchor) - local).manhattanLength() < 1e-6);
        QVERIFY(QMetaObject::invokeMethod(window, "resetView"));
        QCOMPARE(map->center(), QGeoCoordinate(60, 30));
        QCOMPARE(map->zoomLevel(), 10.);
        auto *sample = window->findChild<GeoTiffSource *>("geotiffA");
        QVERIFY(sample);
        if (sample->supported()) {
            QVERIFY(QMetaObject::invokeMethod(window, "showGeoTiff"));
            QTRY_VERIFY(sample->ready());
            QCOMPARE(map->center(), sample->center());
            QCOMPARE(a->source(), sample);
            QCOMPARE(b->opacity(), 0.);

            QVERIFY(QMetaObject::invokeMethod(window, "showIsland"));
            QVERIFY(a->z() < b->z());
            QCOMPARE(a->opacity(), 1.);
            QCOMPARE(b->opacity(), .5);
            QCOMPARE(a->source()->tileUrl(0,0,0).host(), "tile.openstreetmap.org");
            // Keep the automated test offline before the first polish.
            fadeA->setProperty("value", 0.);
            auto *island = qobject_cast<GeoTiffSource *>(b->source());
            QVERIFY(island);
            QTRY_VERIFY(island->ready());
            QCOMPARE(map->center(), QGeoCoordinate(24.44, -77.96));
            const auto markers = [&] {
                QList<QQuickItem *> items;
                for (auto *item : map->childItems())
                    if (item->objectName().startsWith("station"))
                        items.append(item);
                return items;
            };
            QTRY_COMPARE(markers().size(), 9);
            const auto checkPositions = [&] {
                for (auto *item : markers()) {
                    auto geo = item->property("coordinate").value<QGeoCoordinate>();
                    if (!geo.isValid() || !item->isVisible() ||
                        (item->position() + QPointF(13,13) - map->fromCoordinate(geo)).manhattanLength() > .1)
                        return false;
                }
                return true;
            };
            QTRY_VERIFY(checkPositions());
            map->setBearing(30);
            map->pan(20, -40);
            QTRY_VERIFY(checkPositions());
        }
    }

    void httpTiles()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QStringList paths;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine())
                    return;
                const auto path = socket->readLine().split(' ').at(1);
                paths << QString::fromUtf8(path);
                // Simulate slow margins by serving only the center tile for this source.
                if (path.startsWith("/slow/") && path != "/slow/3/4/3.png")
                    return;
                socket->readAll();
                QImage image(256, 256, QImage::Format_RGB32);
                image.fill(path.startsWith("/a/") ? Qt::red : Qt::blue);
                QBuffer body;
                body.open(QIODevice::WriteOnly);
                image.save(&body, "PNG");
                socket->write("HTTP/1.1 200 OK\r\nCache-Control: public, max-age=600\r\nContent-Type: image/png\r\nConnection: close\r\n\r\n");
                socket->write(body.data());
                socket->disconnectFromHost();
            });
        });
        QQuickWindow window;
        window.resize(400, 200);
        ExtendedMap map(window.contentItem());
        map.setSize({300, 100});
        map.setPosition({50, 50});
        map.setZoomLevel(0);
        const QString base = QString("http://127.0.0.1:%1/").arg(server.serverPort());
        XyzTileSource source;
        source.diskCacheEnabled = true;
        source.setUrlTemplate(base + "a/{z}/{x}/{y}.png");
        map.setSource(&source);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(window.grabWindow().pixelColor(200, 100), QColor(Qt::red));
        QCOMPARE(window.grabWindow().pixelColor(55, 100), QColor(Qt::red));
        QCOMPARE(window.grabWindow().pixelColor(45, 100), window.color());
        QCOMPARE(paths, QStringList{"/a/0/0/0.png"});
        source.setUrlTemplate(base + "b/{z}/{x}/{y}.png");
        QTRY_COMPARE(window.grabWindow().pixelColor(200, 100), QColor(Qt::blue));
        QCOMPARE(paths.size(), 2);
        source.setUrlTemplate(base + "a/{z}/{x}/{y}.png");
        QTRY_COMPARE(window.grabWindow().pixelColor(200, 100), QColor(Qt::red));
        QCOMPARE(paths.size(), 2);
        source.setUrlTemplate(base + "b/{z}/{x}/{y}.png");
        map.setSize({40, 40});
        map.setCenter({60, 30});
        map.setZoomLevel(10);
        QTRY_VERIFY(paths.contains("/b/10/597/297.png"));
        source.setProjection(XyzTileSource::EllipsoidalMercator);
        QTRY_VERIFY(paths.contains("/b/10/597/298.png"));
        map.setSource(nullptr);
        QTRY_COMPARE(window.grabWindow().pixelColor(200, 100), window.color());
        map.setCenter({21.943, 22.5});
        map.setBearing(37);
        map.setZoomLevel(3);
        source.setProjection(XyzTileSource::WebMercator);
        source.setUrlTemplate(base + "slow/{z}/{x}/{y}.png");
        map.setSource(&source);
        QTRY_COMPARE(window.grabWindow().pixelColor(70, 70), QColor(Qt::blue));
        QVERIFY(paths.filter("/slow/").size() > 1);
        map.setSource(nullptr);
    }
};

QTEST_MAIN(QuickTest)
#include "test_quick.moc"
