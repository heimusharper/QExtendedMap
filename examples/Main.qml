import QtQuick
import QtPositioning
import QExtendedMap

Window {
    id: root
    width: 1120
    height: 680
    minimumWidth: 820
    minimumHeight: 420
    visible: true
    color: "#f6f7f3"
    title: "QExtendedMap · Сравнение проекций"
    readonly property var reference: QtPositioning.coordinate(60, 30)
    property var location: reference
    property real level: 10

    function resetView() {
        location = reference
        level = 10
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
        text: "Синтетический рельеф   /   XYZ  256 × 256"
        font.pixelSize: 13; color: "#47656a"
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 24; y: 23; spacing: 8
        Action { label: "−"; onTriggered: root.level = Math.max(0, root.level - 1) }
        Text { width: 72; height: 36; text: "z  " + root.level.toFixed(2); color: "#173d40"
               horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
        Action { label: "+"; onTriggered: root.level = Math.min(19, root.level + 1) }
        Action { label: "К точке 60°, 30°"; onTriggered: root.resetView() }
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
            center: root.location
            zoomLevel: root.level
            onCenterChanged: {
                if (center !== root.location)
                    root.location = QtPositioning.coordinate(Math.max(-85.0511287798066,
                        Math.min(85.0511287798066, center.latitude)), center.longitude)
            }
            onZoomLevelChanged: root.level = zoomLevel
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
        Panel { heading: "EPSG:3395    Эллипсоид"; provider: ellipsoidSource }
    }
    Text {
        x: 24; y: parent.height - 40
        text: "Центр   " + root.location.latitude.toFixed(6) + "°    " + root.location.longitude.toFixed(6) + "°"
        color: "#173d40"; font.pixelSize: 14
    }
    Text {
        anchors.right: parent.right; anchors.rightMargin: 24; y: parent.height - 40
        text: "Перетаскивание — сдвиг     Колесо — масштаб"
        font.pixelSize: 14; color: "#47656a"
    }
}
