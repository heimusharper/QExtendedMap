import QtQuick
import QtPositioning
import QExtendedMap

ExtendedMap {
    width: 500
    height: 400
    center: QtPositioning.coordinate(60, 30)
    zoomLevel: 8
    source: XyzTileSource {}
    MapQuickItem {
        objectName: "marker"
        coordinate: QtPositioning.coordinate(60.2, 29.5)
        anchorPoint: Qt.point(5, 9)
        sourceItem: Rectangle { width: 12; height: 14; color: "red" }
    }
    MapPolyline {
        objectName: "route"
        path: [QtPositioning.coordinate(59.8, 29.3), QtPositioning.coordinate(59.8, 30.7)]
        line.color: "blue"
        line.width: 7
    }
    MapPolygon {
        objectName: "area"
        path: [QtPositioning.coordinate(60.1, 30.3),
               QtPositioning.coordinate(60.1, 30.7),
               QtPositioning.coordinate(60.3, 30.7),
               QtPositioning.coordinate(60.3, 30.3)]
        color: "magenta"
        border.width: 0
    }
    MapCircle {
        objectName: "circle"
        center: QtPositioning.coordinate(60, 30)
        radius: 12000
        color: "cyan"
        border.width: 0
    }
}
