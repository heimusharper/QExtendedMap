import QtQuick
import QtPositioning
import QExtendedMap

Window {
    id: root
    width: 1120
    height: 680
    minimumWidth: 1040
    minimumHeight: 420
    visible: true
    color: "#f6f7f3"
    title: "QExtendedMap · Сравнение проекций"
    readonly property var reference: QtPositioning.coordinate(60, 30)
    property var location: reference
    property real level: 10
    property real headingAngle: 0
    property real pitch: 0

    function perspectiveView() {
        headingAngle = 26
        pitch = 42
    }
    property bool overlays: true
    property bool utm: false
    property real contourOpacity: 0.62

    function resetView() {
        location = reference
        level = 10
        headingAngle = 0
        pitch = 0
    }

    component Action: Rectangle {
        required property string label
        signal triggered()
        width: text.width + 26
        height: 36
        radius: 7
        color: mouse.containsMouse ? "#28675e" : "#163f41"
        Text { id: text; anchors.centerIn: parent; text: parent.label; color: "white"; font.pixelSize: 15 }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: parent.triggered() }
    }

    Text {
        x: 24; y: 17
        text: "QExtendedMap"
        font.pixelSize: 24; font.bold: true; color: "#173d40"
    }
    Text {
        x: 24; y: 51
        text: "ПКМ   ·   поворот и наклон"
        font.pixelSize: 13; color: "#47656a"
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 24; y: 23; spacing: 8
        Action {
            label: root.pitch || root.headingAngle ? "Вид сверху" : "Перспектива"
            onTriggered: {
                if (root.pitch || root.headingAngle) {
                    root.pitch = 0
                    root.headingAngle = 0
                } else root.perspectiveView()
            }
        }
        Action {
            visible: projAvailable
            label: root.utm ? "Вернуть 3395" : "UTM 36N"
            onTriggered: root.utm = !root.utm
        }
        Action {
            label: root.overlays ? "Скрыть объекты" : "Показать объекты"
            onTriggered: root.overlays = !root.overlays
        }
        Action { label: "−"; onTriggered: root.level = Math.max(0, root.level - 1) }
        Text { width: 72; height: 36; text: "z  " + root.level.toFixed(2); color: "#173d40"
               horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
        Action { label: "+"; onTriggered: root.level = Math.min(19, root.level + 1) }
        Action { label: "К точке 60°, 30°"; onTriggered: root.resetView() }
    }

    component Waypoint: MapQuickItem {
        required property string label
        visible: root.overlays
        anchorPoint: Qt.point(15, 15)
        sourceItem: Rectangle {
            width: 30; height: 30; radius: 15
            color: "#193778"; border.color: "white"; border.width: 2
            Text {
                anchors.centerIn: parent
                text: waypoint.label
                color: "white"; font.bold: true; font.pixelSize: 14
            }
        }
        id: waypoint
    }

    component Panel: Rectangle {
        id: panel
        required property string heading
        required property XyzTileSource provider
        width: (root.width - 60) / 2
        height: root.height - 146
        color: "#dce6e5"
        ExtendedMap {
            id: map
            objectName: panel.provider === webSource ? "sphere" : "ellipsoid"
            anchors.fill: parent
            source: panel.provider
            crs: root.utm && panel.provider === ellipsoidSource ? "EPSG:32636" : ""
            baseResolution: 78271.516964
            center: root.location
            zoomLevel: root.level
            bearing: root.headingAngle
            tilt: root.pitch
            onBearingChanged: root.headingAngle = bearing
            onTiltChanged: root.pitch = tilt
            onCenterChanged: {
                if (center !== root.location)
                    root.location = QtPositioning.coordinate(Math.max(-85.0511287798066,
                        Math.min(85.0511287798066, center.latitude)), center.longitude)
            }
            onZoomLevelChanged: root.level = zoomLevel

            readonly property var start: QtPositioning.coordinate(59.916, 29.76)
            readonly property var finish: QtPositioning.coordinate(60.075, 30.195)
            RasterTileLayer {
                objectName: "contourLayer"
                source: contourSource
                opacity: root.contourOpacity
                visible: opacity > 0
            }
            MapPolygon {
                visible: root.overlays
                path: [QtPositioning.coordinate(59.954, 30.088),
                       QtPositioning.coordinate(59.971, 30.21),
                       QtPositioning.coordinate(59.937, 30.279),
                       QtPositioning.coordinate(59.887, 30.222),
                       QtPositioning.coordinate(59.902, 30.115)]
                color: "#44bd6505"
                border.color: "#ab580b"
                border.width: 2
            }
            MapCircle {
                visible: root.overlays
                center: QtPositioning.coordinate(60.067, 29.827)
                radius: 3900
                color: "#304253b5"
                border.color: "#394ca0"
                border.width: 2
            }
            MapPolyline {
                visible: root.overlays
                path: [map.start, QtPositioning.coordinate(59.947, 29.84),
                       QtPositioning.coordinate(59.944, 29.947),
                       QtPositioning.coordinate(59.971, 30.006),
                       QtPositioning.coordinate(60.015, 30.068),
                       QtPositioning.coordinate(60.031, 30.057),
                       QtPositioning.coordinate(60.063, 30.103), map.finish]
                line.width: 5
                line.color: "#29469a"
            }
            Waypoint { coordinate: map.start; label: "A" }
            Waypoint { coordinate: map.finish; label: "B" }
            Rectangle {
                anchors.centerIn: parent
                width: 30; height: 30; radius: 15
                color: "transparent"; border.width: 2; border.color: "#163f41"
            }
        }
        Rectangle {
            x: 14; y: 14; height: 36; width: headingText.width + 24
            radius: 6; color: "#faffffff"
            Text { id: headingText; anchors.centerIn: parent; text: panel.heading
                   color: "#173d40"; font.pixelSize: 14; font.bold: true }
        }
    }

    Row {
        x: 24; y: 84; spacing: 12
        Panel { heading: "EPSG:3857    Сфера"; provider: webSource }
        Panel { heading: root.utm ? "EPSG:32636    UTM 36N" : "EPSG:3395    Эллипсоид"; provider: ellipsoidSource }
    }
    Text {
        x: 24; y: parent.height - 40
        text: root.location.latitude.toFixed(5) + "°    " + root.location.longitude.toFixed(5)
              + "°       Поворот  " + Math.round(root.headingAngle) + "°     Наклон  " + Math.round(root.pitch) + "°"
        color: "#173d40"; font.pixelSize: 14
    }
    Row {
        anchors.right: parent.right
        anchors.rightMargin: 24
        y: parent.height - 48
        spacing: 14
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "Изолинии · EPSG:3395"
            color: "#173d40"; font.pixelSize: 14
        }
        Item {
            id: slider
            width: Math.min(210, root.width * 0.19); height: 34
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width; height: 5; radius: 2.5; color: "#d1dedb"
                Rectangle { width: parent.width * root.contourOpacity; height: 5; radius: 2.5; color: "#246864" }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16; height: 16; radius: 8; color: "#163f41"
                    x: parent.width * root.contourOpacity - 8
                }
            }
            MouseArea {
                anchors.fill: parent
                onPressed: mouse => root.contourOpacity = Math.max(0, Math.min(1, mouse.x / width))
                onPositionChanged: mouse => root.contourOpacity = Math.max(0, Math.min(1, mouse.x / width))
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: 44; text: Math.round(root.contourOpacity * 100) + "%"
            color: "#173d40"; font.pixelSize: 14
        }
    }
}
