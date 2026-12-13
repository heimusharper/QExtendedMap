import QtQuick
import QtPositioning
import QExtendedMap

ExtendedMap {
    width: 256
    height: 256
    center: QtPositioning.coordinate(60, 30)
    zoomLevel: 10
    projection: XyzTileSource.WebMercator
    RasterTileLayer {
        objectName: "upper"
        opacity: 0.5
    }
}
