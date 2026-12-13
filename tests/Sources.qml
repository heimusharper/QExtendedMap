import QtQuick
import QtPositioning
import QExtendedMap

ExtendedMap {
    width: 40
    height: 40
    center: QtPositioning.coordinate(60, 30)
    zoomLevel: 1
    source: WmtsTileSource {
        layer: "world"
        matrixSet: "geographic"
        crs: "EPSG:4326"
        matrices: [{ id: "level-A", originX: -180, originY: 90,
                     resolution: 180 / 256, columns: 2, rows: 1 }]
    }
    MbTilesSource { objectName: "archive" }
}
