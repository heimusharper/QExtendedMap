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
    title: "QExtendedMap · Map layers"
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
    property bool island: false
    // Approximate eastern shoreline traced on the embedded Rasterio sample.
    readonly property var coast: [
            [25.1648, -78.04838], [25.11238, -77.99352], [25.05441, -77.9661],
            [25.00471, -77.96914], [24.93564, -77.93867], [24.86377, -77.91124],
            [24.80016, -77.86248], [24.73652, -77.79543], [24.67284, -77.74058],
            [24.61467, -77.72229], [24.5537, -77.72534], [24.48438, -77.71925],
            [24.4511, -77.72839], [24.42335, -77.7101], [24.34563, -77.68572],
            [24.30676, -77.66744], [24.24564, -77.62782], [24.21507, -77.60649],
            [24.16781, -77.5882], [24.12054, -77.55163], [24.04263, -77.53944],
            [23.99809, -77.52725], [23.92847, -77.50592], [23.87832, -77.49982],
            [23.79748, -77.52725], [23.74728, -77.55468], [23.71659, -77.59125]
    ].map(p => QtPositioning.coordinate(p[0], p[1]))
    function sampleCoast(line, count) {
        const distances = [0]
        for (let i = 1; i < line.length; ++i)
            distances.push(distances[i-1] + line[i-1].distanceTo(line[i]))
        const result = []
        let segment = 1
        for (let n = 0; n < count; ++n) {
            const d = distances[distances.length - 1] * n / (count - 1)
            while (segment < line.length - 1 && distances[segment] < d) ++segment
            const start = line[segment-1]
            result.push(start.atDistanceAndAzimuth(d - distances[segment-1], start.azimuthTo(line[segment])))
        }
        return result
    }
    readonly property var stations: sampleCoast(coast, 9)
    function showIsland() {
        if (!layerB.hasRaster) return
        island = true
        objects.value = 1
        swapped = false
        resetView()
        layerA.showOsm()
        layerB.strength = 0.5
        layerB.showRaster()
    }
    function showGeoTiff() {
        layerB.strength = 0
        objects.value = 0
        layerA.showRaster()
    }
    function perspectiveView() { map.bearing = 26; map.tilt = 42 }
    function resetView() {
        map.center = island ? QtPositioning.coordinate(24.44, -77.96) : reference
        map.zoomLevel = island ? 8.85 : 10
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
        readonly property bool hasRaster: raster.supported
        function showOsm() {
            mode = 5
            online.select(mode, map)
            strength = 1
        }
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
            onLoaded: if (control.rasterMode && !(root.island && file.toString() === "qrc:/examples/RGB.byte.tif"))
                          fitToMap(map)
        }
        FileDialog {
            id: picker
            title: "Open GeoTIFF"
            acceptLabel: "Open"; rejectLabel: "Cancel"
            nameFilters: ["GeoTIFF (*.tif *.tiff *.TIF *.TIFF)"]
            onAccepted: raster.file = selectedFile
        }
        readonly property string copyright: online.copyright
        readonly property bool yandex: (mode === 2 || mode === 3) && online.urlTemplate !== "" && strength > 0
        readonly property XyzTileSource selected: rasterMode ? raster : mode === 0 ? demoSource : online
        function failed(message) {
            if (yandex && (message.startsWith("HTTP 401") || message.startsWith("HTTP 403")))
                message = "Yandex · Check access and API key"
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
            text: "Layer " + control.letter
            font.pixelSize: 16; font.bold: true; color: "#173d40"
        }
        Text {
            anchors.right: parent.right; anchors.rightMargin: 14; y: 14
            text: control.above ? "Top" : "Bottom"
            font.pixelSize: 13; color: "#47656a"
        }
        Selector {
            id: provider
            x: 14; y: 42; width: parent.width - 28
            objectName: "provider" + control.letter
            model: [control.demoName, "Google Maps", "Yandex · Ellipsoid", "Yandex · Sphere", "Custom XYZ"].concat(Array.from(online.publicNames), raster.supported ? ["GeoTIFF · File"] : [])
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
            title: "Opacity"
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
                text: "Open…"; color: "#176763"; font.underline: true; font.pixelSize: 13
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: picker.open() }
            }
            Text {
                text: raster.ready ? "Fit to map" : ""; color: "#176763"; font.underline: true; font.pixelSize: 13
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: raster.fitToMap(map) }
            }
            Text {
                width: raster.ready ? 120 : 182; elide: Text.ElideRight; font.pixelSize: 12
                text: raster.errorString || raster.crs || "Loading…"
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
        x: 24; y: 49; text: "Right-drag to rotate and tilt"
        font.pixelSize: 13; color: "#47656a"
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 24; y: 22; spacing: 9
        Action {
            label: map.tilt || map.bearing ? "Top view" : "Perspective"
            onTriggered: {
                if (map.tilt || map.bearing) { map.tilt = 0; map.bearing = 0 }
                else root.perspectiveView()
            }
        }
        Action { label: "−"; onTriggered: map.zoomLevel = Math.max(0, map.zoomLevel - 1) }
        Text { width: 72; height: 36; text: "z  " + map.zoomLevel.toFixed(2); color: "#173d40"
               horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
        Action { label: "+"; onTriggered: map.zoomLevel = Math.min(19, map.zoomLevel + 1) }
        Action { label: root.island ? "Back to island" : "Back to 60°, 30°"; onTriggered: root.resetView() }
        Action { label: root.diagnostics ? "Hide stats" : "Diagnostics"
                 onTriggered: root.diagnostics = !root.diagnostics }
    }

    Item {
        id: sidebar
        width: 306
        anchors.right: parent.right; anchors.rightMargin: 24
        y: 84; height: parent.height - 105
        Text {
            text: "Layers"; font.pixelSize: 21; font.bold: true; color: "#173d40"
            y: 4
        }
        Action {
            objectName: "swap"
            anchors.right: parent.right
            label: "⇅  Swap layers"
            onTriggered: root.swapped = !root.swapped
        }
        LayerControl {
            id: layerA; letter: "A"; width: parent.width; above: root.swapped
            y: above ? 49 : 226
            demoSource: webSource; demoName: "Demo · Relief"; strength: 1
        }
        LayerControl {
            id: layerB; letter: "B"; width: parent.width; above: !root.swapped
            y: above ? 49 : 226
            demoSource: ellipsoidSource; demoName: "Demo · Elevation"; strength: 1
        }
        Fade { id: objects; objectName: "fadeObjects"; y: 412; title: "Map features"; width: parent.width }
        Text {
            y: 479; text: "Map projection"
            font.pixelSize: 14; font.bold: true; color: "#173d40"
        }
        Selector {
            id: target
            y: 503; width: parent.width
            model: projAvailable ? ["EPSG:3857 · Web Mercator", "EPSG:3395 · World Mercator", root.island ? "EPSG:32618 · UTM 18N" : "EPSG:32636 · UTM 36N"]
                                 : ["EPSG:3857 · Web Mercator", "EPSG:3395 · World Mercator"]
            currentIndex: root.utm && projAvailable ? 2 : 0
        }
        Text {
            y: 561; visible: parent.height > 591
            text: root.island ? "Andros · 9 sample coastal markers" : "Sample map features"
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
            crs: target.currentIndex === 2 ? (root.island ? "EPSG:32618" : "EPSG:32636") : ""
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
            MapPolygon {
                opacity: objects.value
                visible: root.overlays && !root.island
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
                visible: root.overlays && !root.island
                center: QtPositioning.coordinate(60.067, 29.827)
                radius: 3900
                color: "#304253b5"
                border.color: "#394ca0"
                border.width: 2
            }
            MapPolyline {
                opacity: objects.value
                visible: root.overlays && !root.island
                path: [map.start, QtPositioning.coordinate(59.947, 29.84),
                       QtPositioning.coordinate(59.944, 29.947),
                       QtPositioning.coordinate(59.971, 30.006),
                       QtPositioning.coordinate(60.015, 30.068),
                       QtPositioning.coordinate(60.031, 30.057),
                       QtPositioning.coordinate(60.063, 30.103), map.finish]
                line.width: 5
                line.color: "#29469a"
            }
            Waypoint { visible: root.overlays && !root.island; opacity: objects.value; coordinate: map.start; label: "A" }
            Waypoint { visible: root.overlays && !root.island; opacity: objects.value; coordinate: map.finish; label: "B" }
            MapPolyline {
                visible: root.island && root.overlays
                opacity: objects.value
                path: root.coast
                line.color: "#163f41"; line.width: 5
            }
            MapPolyline {
                visible: root.island && root.overlays
                opacity: objects.value
                path: root.coast
                line.color: "#ffcd67"; line.width: 2.5
            }
            Repeater {
                model: root.island ? root.stations : []
                delegate: MapQuickItem {
                    id: station
                    required property int index
                    required property var modelData
                    objectName: "station" + index
                    coordinate: modelData
                    anchorPoint: Qt.point(13, 13)
                    visible: root.overlays && objects.value > 0
                    opacity: objects.value
                    sourceItem: Rectangle {
                        width: 26; height: 26; radius: 13
                        border.color: "white"; border.width: 2
                        color: hover.containsMouse ? "#ac480f" : "#123e43"
                        Text {
                            anchors.centerIn: parent
                            text: station.index + 1
                            color: "white"; font.pixelSize: 13; font.bold: true
                        }
                        MouseArea {
                            id: hover; anchors.fill: parent; hoverEnabled: true
                            acceptedButtons: Qt.NoButton
                        }
                        ToolTip.visible: hover.containsMouse
                        ToolTip.text: station.coordinate.latitude.toFixed(5) + "°, "
                                      + station.coordinate.longitude.toFixed(5) + "°"
                    }
                }
            }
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
                text: root.fps + " FPS   ·   Tiles A/B  " + rasterA.tileCount + " / " + rasterB.tileCount
                      + "   ·   Mesh A/B  " + rasterA.warpMs.toFixed(2) + " / " + rasterB.warpMs.toFixed(2) + " ms"
            }
        }
        Image {
            visible: layerA.yandex || layerB.yandex
            anchors.bottom: parent.bottom
            width: 91; height: 48
            source: "qrc:/examples/yandex.png"
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: Qt.openUrlExternally("https://yandex.com/maps/") }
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
              + "°       Bearing  " + Math.round(map.bearing) + "°     Tilt  " + Math.round(map.tilt) + "°"
        color: "#173d40"; font.pixelSize: 14
    }
}
