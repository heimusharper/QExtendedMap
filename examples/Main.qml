import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtPositioning
import QExtendedMap
import MapDemo 1.0

Window {
    id: root
    width: 1180; height: 780
    minimumWidth: 970; minimumHeight: 710
    visible: true
    color: "#f6f7f3"
    title: "QExtendedMap · Слои карты"
    readonly property var reference: QtPositioning.coordinate(60, 30)
    property bool overlays: true
    property bool swapped: false
    property bool diagnostics: false
    property bool utm: false
    property int frames: 0
    property int fps: 0
    onFrameSwapped: { if (diagnostics) frames++ }
    Timer {
        interval: 1000; repeat: true; running: root.diagnostics
        onTriggered: { root.fps = root.frames; root.frames = 0 }
    }
    function showGeoTiff() {
        layerB.strength = 0
        isolines.value = 0
        objects.value = 0
        layerA.showRaster()
    }
    function perspectiveView() { map.bearing = 26; map.tilt = 42 }
    function resetView() {
        map.center = reference
        map.zoomLevel = 10
        map.bearing = 0
        map.tilt = 0
    }
    component Fade: Item {
        id: fade
        required property string title
        property alias value: handle.value
        height: 55
        Text {
            text: fade.title
            color: "#284d50"; font.pixelSize: 13; font.bold: true
        }
        Text {
            anchors.right: parent.right
            text: Math.round(fade.value * 100) + "%"
            color: "#2b655e"; font.pixelSize: 13
        }
        Slider {
            id: handle
            y: 17; width: parent.width; height: 34; from: 0; to: 1
            stepSize: 0.01; value: 1; padding: 0
            Accessible.name: fade.title
            background: Rectangle {
                y: (handle.height-height)/2
                height: 5; radius: 3; color: "#d1dedb"
                Rectangle { width: handle.visualPosition * parent.width; height: 5; radius: 3; color: "#246864" }
            }
            handle: Rectangle {
                x: handle.visualPosition * (handle.width-width)
                y: (handle.height-height)/2
                width: 16; height: 16; radius: 8
                color: handle.pressed ? "#338576" : "#163f41"
            }
        }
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

    component Selector: ComboBox {
        height: 38
        font.pixelSize: 14
        leftPadding: 12; rightPadding: 28
        background: Rectangle {
            radius: 7; color: parent.hovered ? "#e5f1ed" : "#ffffff"
            border.color: parent.activeFocus ? "#28675e" : "#b3c9c4"
        }
        contentItem: Text {
            text: parent.displayText; font: parent.font; color: "#173d40"
            verticalAlignment: Text.AlignVCenter
        }
        indicator: Text {
            text: "⌄"; font.pixelSize: 20; color: "#28675e"
            x: parent.width - 24; y: 2
        }
    }

    component LayerControl: Rectangle {
        id: control
        required property string letter
        required property string demoName
        required property XyzTileSource demoSource
        required property bool above
        property alias strength: fade.value
        property alias mode: provider.currentIndex
        property string problem: ""
        readonly property string credit: strength > 0 ? online.credit : ""
        readonly property int rasterIndex: 5 + online.publicNames.length
        readonly property bool rasterMode: mode === rasterIndex
        function showRaster() {
            if (!raster.supported) return
            mode = rasterIndex
            online.select(0, map)
            if (raster.file.toString() === "") raster.file = "qrc:/examples/RGB.byte.tif"
            else if (raster.ready) raster.fitToMap(map)
        }
        GeoTiffSource {
            id: raster
            objectName: "geotiff" + control.letter
            onLoaded: if (control.rasterMode) fitToMap(map)
        }
        FileDialog {
            id: picker
            title: "Открыть GeoTIFF"
            nameFilters: ["GeoTIFF (*.tif *.tiff *.TIF *.TIFF)"]
            onAccepted: raster.file = selectedFile
        }
        readonly property string copyright: online.copyright
        readonly property bool yandex: (mode === 2 || mode === 3) && online.urlTemplate !== "" && strength > 0
        readonly property XyzTileSource selected: rasterMode ? raster : mode === 0 ? demoSource : online
        function failed(message) {
            if (yandex && (message.startsWith("HTTP 401") || message.startsWith("HTTP 403")))
                message = "Яндекс · проверьте доступ и ключ"
            problem = message
            timeout.restart()
        }
        Timer { id: timeout; interval: 5000; onTriggered: control.problem = "" }
        DemoProvider { id: online }
        height: 166
        color: "#ffffff"; radius: 12
        border.color: "#dce5df"
        Text {
            x: 14; y: 12
            text: "Слой " + control.letter
            font.pixelSize: 16; font.bold: true; color: "#173d40"
        }
        Text {
            anchors.right: parent.right; anchors.rightMargin: 14; y: 14
            text: control.above ? "Верхний" : "Нижний"
            font.pixelSize: 13; color: "#47656a"
        }
        Selector {
            id: provider
            x: 14; y: 42; width: parent.width - 28
            objectName: "provider" + control.letter
            model: [control.demoName, "Google Maps", "Яндекс · эллипсоид", "Яндекс · сфера", "Свой XYZ"].concat(Array.from(online.publicNames), raster.supported ? ["GeoTIFF · файл"] : [])
            onActivated: {
                control.problem = ""
                if (control.rasterMode) control.showRaster()
                else online.select(currentIndex, map)
            }
        }
        Fade {
            id: fade
            objectName: "fade" + control.letter
            x: 14; y: 91; width: parent.width - 28
            title: "Непрозрачность"
        }
        Text {
            x: 14; y: 142; width: parent.width - 28
            visible: !control.rasterMode
            text: online.status || control.problem ||
                  online.crs || (control.selected.projection === XyzTileSource.WebMercator ? "EPSG:3857" : "EPSG:3395")
            color: online.status || control.problem ? "#993f27" : "#54716a"
            font.pixelSize: 12; minimumPixelSize: 10; fontSizeMode: Text.HorizontalFit
        }
        Row {
            visible: control.rasterMode
            x: 14; y: 140; spacing: 10
            Text {
                text: "Открыть…"; color: "#176763"; font.underline: true; font.pixelSize: 13
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: picker.open() }
            }
            Text {
                text: raster.ready ? "Вписать" : ""; color: "#176763"; font.underline: true; font.pixelSize: 13
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: raster.fitToMap(map) }
            }
            Text {
                width: raster.ready ? 120 : 182; elide: Text.ElideRight; font.pixelSize: 12
                text: raster.errorString || raster.crs || "Загрузка…"
                color: raster.errorString ? "#993f27" : "#54716a"
                ToolTip.visible: tip.containsMouse
                ToolTip.text: raster.errorString || raster.file.toString()
                MouseArea { id: tip; anchors.fill: parent; hoverEnabled: true }
            }
        }
    }

    Text {
        x: 24; y: 16; text: "QExtendedMap"
        font.pixelSize: 24; font.bold: true; color: "#173d40"
    }
    Text {
        x: 24; y: 49; text: "ПКМ   ·   поворот и наклон"
        font.pixelSize: 13; color: "#47656a"
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 24; y: 22; spacing: 9
        Action {
            label: map.tilt || map.bearing ? "Вид сверху" : "Перспектива"
            onTriggered: {
                if (map.tilt || map.bearing) { map.tilt = 0; map.bearing = 0 }
                else root.perspectiveView()
            }
        }
        Action { label: "−"; onTriggered: map.zoomLevel = Math.max(0, map.zoomLevel - 1) }
        Text { width: 72; height: 36; text: "z  " + map.zoomLevel.toFixed(2); color: "#173d40"
               horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
        Action { label: "+"; onTriggered: map.zoomLevel = Math.min(19, map.zoomLevel + 1) }
        Action { label: "К точке 60°, 30°"; onTriggered: root.resetView() }
        Action { label: root.diagnostics ? "Скрыть статистику" : "Диагностика"
                 onTriggered: root.diagnostics = !root.diagnostics }
    }

    Item {
        id: sidebar
        width: 306
        anchors.right: parent.right; anchors.rightMargin: 24
        y: 84; height: parent.height - 105
        Text {
            text: "Слои"; font.pixelSize: 21; font.bold: true; color: "#173d40"
            y: 4
        }
        Action {
            objectName: "swap"
            anchors.right: parent.right
            label: "⇅  Поменять местами"
            onTriggered: root.swapped = !root.swapped
        }
        LayerControl {
            id: layerA; letter: "A"; width: parent.width; above: root.swapped
            y: above ? 49 : 226
            demoSource: webSource; demoName: "Демо · рельеф"; strength: 1
        }
        LayerControl {
            id: layerB; letter: "B"; width: parent.width; above: !root.swapped
            y: above ? 49 : 226
            demoSource: ellipsoidSource; demoName: "Демо · высоты"; strength: 0.5
        }
        Fade { id: isolines; objectName: "fadeLines"; y: 412; title: "Изолинии"; width: parent.width; value: 0.62 }
        Fade { id: objects; objectName: "fadeObjects"; y: 469; title: "Объекты"; width: parent.width }
        Text {
            y: 536; text: "Проекция карты"
            font.pixelSize: 14; font.bold: true; color: "#173d40"
        }
        Selector {
            id: target
            y: 560; width: parent.width
            model: projAvailable ? ["EPSG:3857 · сфера", "EPSG:3395 · эллипсоид", "EPSG:32636 · UTM 36N"]
                                 : ["EPSG:3857 · сфера", "EPSG:3395 · эллипсоид"]
            currentIndex: root.utm && projAvailable ? 2 : 0
        }
        Text {
            y: 618; visible: parent.height > 648
            text: "Изолинии и объекты — тестовые данные."
            font.pixelSize: 13; color: "#47656a"
        }
    }

    Rectangle {
        id: canvas
        x: 24; y: 84; width: sidebar.x - 46; height: root.height - 142
        color: "#dce6e5"
        ExtendedMap {
            id: map; objectName: "map"
            anchors.fill: parent
            projection: target.currentIndex === 1 ? XyzTileSource.EllipsoidalMercator : XyzTileSource.WebMercator
            crs: target.currentIndex === 2 ? "EPSG:32636" : ""
            baseResolution: 78271.516964
            center: root.reference
            zoomLevel: 10
            onZoomLevelChanged: if (zoomLevel > 19) zoomLevel = 19
            RasterTileLayer {
                objectName: "rasterA"; id: rasterA
                source: layerA.selected; opacity: layerA.strength
                visible: opacity > 0; z: layerA.above ? -2 : -3
                onTileError: (url, message) => layerA.failed(message)
            }
            RasterTileLayer {
                objectName: "rasterB"; id: rasterB
                source: layerB.selected; opacity: layerB.strength
                visible: opacity > 0; z: layerB.above ? -2 : -3
                onTileError: (url, message) => layerB.failed(message)
            }
            readonly property var start: QtPositioning.coordinate(59.916, 29.76)
            readonly property var finish: QtPositioning.coordinate(60.075, 30.195)
            RasterTileLayer {
                id: contours
                objectName: "contourLayer"
                source: contourSource
                opacity: isolines.value
                visible: opacity > 0
            }
            MapPolygon {
                opacity: objects.value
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
                opacity: objects.value
                visible: root.overlays
                center: QtPositioning.coordinate(60.067, 29.827)
                radius: 3900
                color: "#304253b5"
                border.color: "#394ca0"
                border.width: 2
            }
            MapPolyline {
                opacity: objects.value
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
            Waypoint { opacity: objects.value; coordinate: map.start; label: "A" }
            Waypoint { opacity: objects.value; coordinate: map.finish; label: "B" }
            Rectangle {
                anchors.centerIn: parent
                visible: !layerA.rasterMode && !layerB.rasterMode
                width: 30; height: 30; radius: 15
                color: "transparent"; border.width: 2; border.color: "#163f41"
            }
        }
        Rectangle {
            visible: root.diagnostics; x: 12; y: 12; radius: 6
            width: stats.width + 24; height: 32; color: "#e6163f41"
            Text {
                id: stats; anchors.centerIn: parent; color: "white"; font.pixelSize: 13
                text: root.fps + " FPS   ·   Тайлы A/B  " + rasterA.tileCount + " / " + rasterB.tileCount
                      + "   ·   Сетка A/B  " + rasterA.warpMs.toFixed(2) + " / " + rasterB.warpMs.toFixed(2) + " мс"
            }
        }
        Image {
            visible: layerA.yandex || layerB.yandex
            anchors.bottom: parent.bottom
            width: 88; height: 48
            source: "qrc:/examples/yandex.png"
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: Qt.openUrlExternally("https://yandex.ru/maps/") }
        }
        Rectangle {
            objectName: "osmCredit"
            visible: publicText.text.length > 0
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.bottomMargin: google.credit.length > 0 ? google.height + 22 : 0
            width: Math.min(parent.width - 116, publicText.implicitWidth + 20)
            height: publicText.height + 12; color: "white"
            Text {
                id: publicText; x: 10; y: 6; width: parent.width - 20
                text: [layerA.credit, layerB.credit].filter((v,i,a) => v && a.indexOf(v) === i).join("<br>")
                wrapMode: Text.Wrap; textFormat: Text.StyledText
                font.pixelSize: 13; color: "#174e58"; linkColor: "#174e58"
                onLinkActivated: link => Qt.openUrlExternally(link)
            }
        }
        Rectangle {
            visible: google.credit.length > 0
            width: Math.min(parent.width - 116, google.implicitWidth + 24)
            height: google.height + 12; color: "white"
            anchors.bottom: parent.bottom; anchors.right: parent.right
            Text {
                id: google; x: 10; y: 6; width: parent.width - 20
                property string credit: [layerA.strength > 0 ? layerA.copyright : "",
                                         layerB.strength > 0 ? layerB.copyright : ""]
                                         .filter((v,i,a) => v && a.indexOf(v) === i).join("  ·  ")
                wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: "Google Maps     " + credit
                font.pixelSize: 14; color: "#1f1f1f"
            }
        }
    }
    Text {
        x: 24; y: parent.height - 39
        text: map.center.latitude.toFixed(5) + "°    " + map.center.longitude.toFixed(5)
              + "°       Поворот  " + Math.round(map.bearing) + "°     Наклон  " + Math.round(map.tilt) + "°"
        color: "#173d40"; font.pixelSize: 14
    }
}
