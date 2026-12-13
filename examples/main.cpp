#include "providers.h"
#include "projprojection.h"
#include "reliefsource.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExtensionPlugin>
#include <QQuickWindow>
#include <QTimer>

Q_IMPORT_QML_PLUGIN(QExtendedMapPlugin)

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    qmlRegisterType<DemoProvider>("MapDemo", 1, 0, "DemoProvider");
    ReliefSource web, ellipsoid;
    ellipsoid.setProjection(ReliefSource::EllipsoidalMercator);
    ReliefSource contours(true);
    contours.setProjection(ReliefSource::EllipsoidalMercator);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("projAvailable", qem::ProjProjection::available);
    engine.rootContext()->setContextProperty("contourSource", &contours);
    engine.rootContext()->setContextProperty("webSource", &web);
    engine.rootContext()->setContextProperty("ellipsoidSource", &ellipsoid);
    engine.load(QUrl("qrc:/examples/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    if (app.arguments().contains("--geotiff"))
        QMetaObject::invokeMethod(engine.rootObjects().first(), "showGeoTiff");
    if (app.arguments().contains("--diagnostics"))
        engine.rootObjects().first()->setProperty("diagnostics", true);
    if (app.arguments().contains("--utm"))
        engine.rootObjects().first()->setProperty("utm", true);
    if (app.arguments().contains("--perspective"))
        QMetaObject::invokeMethod(engine.rootObjects().first(), "perspectiveView");
    if (argc >= 3 && app.arguments().at(1) == "--snapshot") {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QTimer::singleShot(2000, window, [window, &app] {
            app.exit(window->grabWindow().save(app.arguments().at(2)) ? 0 : 1);
        });
    }
    return app.exec();
}
