#include "projprojection.h"
#include "maptransform.h"
#include "tilematrix.h"
#include <QtTest/QTest>
#include <limits>

using namespace qem;

class CoreTest : public QObject {
    Q_OBJECT
    const std::shared_ptr<Mercator> web = std::make_shared<Mercator>(Mercator::Model::Web);
    const std::shared_ptr<Mercator> ell = std::make_shared<Mercator>(Mercator::Model::Ellipsoidal);
    const double world = *web->horizontalPeriod();

private slots:
    void perspective()
    {
        for (auto crs : {web, ell}) {
            for (double angle : {0., 37., 90., 225., 359.}) {
                for (double tilt : {0., 42., 60.}) {
                    MapCamera camera{{60, 179.99}, {801, 601}, 10.5, angle, tilt};
                    MapTransform view(crs, camera, world/256);
                    for (int y = 0; y <= 600; y += 100) {
                        for (int x = 0; x <= 800; x += 100) {
                            const QPointF pixel(x, y);
                            const auto back = view.fromCoordinate(view.toCoordinate(pixel));
                            QVERIFY(back && (*back - pixel).manhattanLength() < 1e-6);
                        }
                    }
                }
            }
        }
        const MapTransform view(web, {{0, 0}, {400, 400}, 0, 0, 60}, 1);
        const auto far = view.projectedToScreen({0, 100});
        const auto near = view.projectedToScreen({0, -100});
        QVERIFY(near.y() - 200 > 200 - far.y());
        QVERIFY(!std::isfinite(view.projectedToScreen({0, -1000}).x()));
        QVERIFY_EXCEPTION_THROWN(MapTransform(web, {{0, 0}, {20, 20}, 0, 0, 61}, 1),
                                 std::invalid_argument);
    }

#ifdef QEM_PROJ
    void utm()
    {
        ProjProjection utm("EPSG:32636");
        QVERIFY(utm.isValid());
        const auto p = utm.forward({60, 33});
        QVERIFY(p);
        QVERIFY(std::abs(p->x() - 500000) < .001);
        QVERIFY(std::abs(p->y() - 6651411.19036) < .001);
        QVERIFY(utm.inverse(*p).distanceTo({60, 33}) < .001);
        ProjProjection geographic("EPSG:4326");
        QCOMPARE(*geographic.forward({60, 33}), QPointF(33, 60));
        QVERIFY(!ProjProjection("EPSG:99999999").isValid());
    }
#endif
    void referencePoints()
    {
        const QGeoCoordinate geo(60, 30);
        const auto a = web->forward(geo);
        const auto b = ell->forward(geo);
        QVERIFY(a && b);
        QVERIFY(std::abs(a->x() - 3339584.723798207) < 1e-6);
        QCOMPARE(a->x(), b->x());
        QVERIFY(std::abs(a->y() - 8399737.889818357) < 1e-6);
        QVERIFY(std::abs(b->y() - 8362698.548500747) < 1e-6);
        QVERIFY(std::abs((a->y() - b->y()) * 262144 / world - 242.286639) < 1e-6);
    }

    void roundTrip()
    {
        for (auto crs : {web, ell}) {
            for (int lat = -89; lat <= 89; ++lat) {
                for (int lon = -180; lon <= 180; lon += 15) {
                    const auto p = crs->forward({double(lat), double(lon)});
                    QVERIFY(p);
                    const auto geo = crs->inverse(*p);
                    QVERIFY(std::abs(geo.latitude() - lat) < 1e-10);
                    QVERIFY(std::abs(geo.longitude() - lon) < 1e-10);
                }
            }
        }
    }

    void domain()
    {
        for (auto crs : {web, ell}) {
            QVERIFY(!crs->forward({}));
            QVERIFY(!crs->forward({90, 0}));
            QVERIFY(!crs->forward({-90, 0}));
            QVERIFY(!crs->inverse({0, std::numeric_limits<double>::infinity()}).isValid());
            QVERIFY(!crs->inverse({0, 1e10}).isValid());
        }
        QVERIFY_EXCEPTION_THROWN(MapTransform(web, {{90, 0}, {20, 20}}, 1), std::invalid_argument);
        QVERIFY_EXCEPTION_THROWN(MapTransform(ell, {{0, 0}, {20, 20}}, 0), std::invalid_argument);
    }

    void camera()
    {
        for (auto crs : {web, ell}) {
            const MapCamera camera{{53.1959, 50.1002}, {801, 601}, 18.5, 37};
            const MapTransform view(crs, camera, world / 256);
            QCOMPARE(*view.fromCoordinate(camera.center), QPointF(400.5, 300.5));
            for (QPointF p : {QPointF(0, 0), QPointF(620, 480), QPointF(801, 601)}) {
                const auto back = view.fromCoordinate(view.toCoordinate(p));
                QVERIFY(back && (*back - p).manhattanLength() < 1e-6);
            }
        }
        const MapTransform east(web, {{0, 0}, {200, 200}, 0, 90}, 1);
        QCOMPARE(east.projectedToScreen({10, 0}), QPointF(100, 90));
        QCOMPARE(east.projectedToScreen({0, 10}), QPointF(90, 100));
    }

    void dateline()
    {
        const MapTransform view(ell, {{0, 179}, {360, 180}}, world / 360);
        const auto p = view.fromCoordinate({0, -179});
        QVERIFY(p);
        QCOMPARE(*p, QPointF(182, 90));
        QVERIFY(std::abs(view.toCoordinate(*p).longitude() + 179) < 1e-10);
    }

    void rectangularMatrix()
    {
        TileMatrix grid{{-100, 100}, 3, 2, {100, 50}, 2, 1};
        QVERIFY((grid.tileAt({-100, 100}) == TileIndex{0, 0}));
        QVERIFY((grid.tileAt({100, 50}) == TileIndex{1, 1}));
        QCOMPARE(*grid.bounds({2, 1}), QRectF(300, 0, 200, 50));
        QVERIFY(!grid.tileAt({500, 100}));
        QVERIFY(!grid.tileAt({0, 0}));
        QVERIFY(!grid.bounds({3, 0}));
        grid.resolutionX = 0;
        QVERIFY(!grid.tileAt({0, 90}));
    }

    void sourceAndView()
    {
        const double res = world / 262144;
        const TileMatrix grid{{-world / 2, world / 2}, 1024, 1024, {256, 256}, res, res};
        const QGeoCoordinate center(60, 30);
        const MapTransform view(web, {center, {800, 600}, 10}, world / 256);
        const QPointF sourcePoint = *ell->forward(center);
        QCOMPARE(grid.tileAt(sourcePoint)->row, 298);
        QCOMPARE(grid.tileAt(*web->forward(center))->row, 297);
        const auto pixel = view.fromCoordinate(ell->inverse(sourcePoint));
        QVERIFY(pixel && (*pixel - QPointF(400, 300)).manhattanLength() < 1e-7);
    }
};

QTEST_APPLESS_MAIN(CoreTest)
#include "test_core.moc"
