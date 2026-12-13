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
        ReliefSource web, ell;
        ell.setProjection(XyzTileSource::EllipsoidalMercator);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("webSource", &web);
        engine.rootContext()->setContextProperty("ellipsoidSource", &ell);
        engine.load(QUrl("qrc:/examples/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *a = window->findChild<ExtendedMap *>("sphere");
        auto *b = window->findChild<ExtendedMap *>("ellipsoid");
        QVERIFY(a && b);
        QCOMPARE(a->center(), QGeoCoordinate(60, 30));
        for (auto *map : {a, b}) {
            const auto center = map->mapToScene(map->boundingRect().center()).toPoint();
            QTRY_COMPARE(window->grabWindow().pixelColor(center), QColor("#d64a2f"));
        }
        QCOMPARE(window->grabWindow().pixelColor(5, 5), QColor("#f6f7f3"));
        const QPoint start(300, 240);
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        QTest::mouseMove(window, start + QPoint(40, 20));
        QTest::mouseRelease(window, Qt::LeftButton, {}, start + QPoint(40, 20));
        QVERIFY(a->center().longitude() < 30);
        QCOMPARE(a->center(), b->center());
        const QPointF local(145, 196);
        const auto anchor = b->toCoordinate(local);
        const auto pos = b->mapToScene(local);
        QWheelEvent wheel(pos, window->mapToGlobal(pos), {}, {0, 60}, Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QCOMPARE(b->zoomLevel(), 10.5);
        QCOMPARE(a->zoomLevel(), b->zoomLevel());
        QCOMPARE(a->center(), b->center());
        QVERIFY((b->fromCoordinate(anchor) - local).manhattanLength() < 1e-6);
        QVERIFY(QMetaObject::invokeMethod(window, "resetView"));
        QCOMPARE(a->center(), QGeoCoordinate(60, 30));
        QCOMPARE(b->zoomLevel(), 10.);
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
                socket->readAll();
                QImage image(256, 256, QImage::Format_RGB32);
                image.fill(path.startsWith("/a/") ? Qt::red : Qt::blue);
                QBuffer body;
                body.open(QIODevice::WriteOnly);
                image.save(&body, "PNG");
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nConnection: close\r\n\r\n");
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
        map.setSize({40, 40});
        map.setCenter({60, 30});
        map.setZoomLevel(10);
        QTRY_VERIFY(paths.contains("/b/10/597/297.png"));
        source.setProjection(XyzTileSource::EllipsoidalMercator);
        QTRY_VERIFY(paths.contains("/b/10/597/298.png"));
        map.setSource(nullptr);
        QTRY_COMPARE(window.grabWindow().pixelColor(200, 100), window.color());
    }
};

QTEST_MAIN(QuickTest)
#include "test_quick.moc"
