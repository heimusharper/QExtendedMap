import QtQuick
import QtPositioning
import QExtendedMap
ExtendedMap {
    center: QtPositioning.coordinate(60, 30)
    zoomLevel: 10
    source: XyzTileSource {
        projection: XyzTileSource.EllipsoidalMercator
        urlTemplate: "https://tiles.example.org/{z}/{x}/{y}.png"
    }
}
