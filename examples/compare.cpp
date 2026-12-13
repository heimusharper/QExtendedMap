#include "maptransform.h"
#include "tilematrix.h"
#include <QTextStream>

int main()
{
    using namespace qem;
    QTextStream out(stdout);
    out.setRealNumberNotation(QTextStream::FixedNotation);
    out.setRealNumberPrecision(3);
    const auto web = std::make_shared<Mercator>(Mercator::Model::Web);
    const auto ellipsoid = std::make_shared<Mercator>(Mercator::Model::Ellipsoidal);
    const double world = *web->horizontalPeriod();
    const MapCamera camera{{0, 0}, {1024, 768}, 10};
    const MapTransform a(web, camera, world / 256);
    const MapTransform b(ellipsoid, camera, world / 256);
    const double resolution = world / (256 * 1024);
    const TileMatrix grid{{-world / 2, world / 2}, 1024, 1024, {256, 256}, resolution, resolution};
    out << "latitude\trow 3857\trow 3395\tdelta Y (px at z10)\n";
    for (double lat : {-80., -60., 0., 45., 60., 80.}) {
        const QGeoCoordinate geo(lat, 50);
        out << lat << '\t' << grid.tileAt(*web->forward(geo))->row << "\t\t"
            << grid.tileAt(*ellipsoid->forward(geo))->row << "\t\t"
            << b.fromCoordinate(geo)->y() - a.fromCoordinate(geo)->y() << '\n';
    }
}
