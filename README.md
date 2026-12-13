# QExtendedMap

QExtendedMap is a Qt Quick map component that displays raster layers in different
coordinate reference systems (CRSs) on the same map. It supports XYZ, WMTS,
raster MBTiles, GeoTIFF and custom projections through PROJ.

Version 0.7 includes a C++ core, a static QML module, two examples and tests.
The project does not require Qt Location.

## Build and run

Use CMake 3.21 or later, a C++20 compiler and Qt 6.8 or later. The core requires
Qt Core and Positioning. The Qt Quick module also requires Qt Quick, Network,
Concurrent, Xml and the SQLite3 library and headers. Install Qt Test for the
test suite and the QtQuick, QtQuick.Controls.Basic, QtQuick.Dialogs and
QtPositioning QML modules for the demo.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/compare_projections
./build/map_demo
```

Pass these options to the first CMake command as needed.

| Option | Effect |
| --- | --- |
| `-DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/gcc_64` | Locate Qt outside the system search paths. |
| `-DQEM_QUICK=OFF` | Build without the Qt Quick module and GUI demo. |
| `-DBUILD_TESTING=OFF` | Skip the tests and the Qt Test dependency. |
| `-DQEM_PROJ=OFF` | Use only the built-in Mercator projections. |
| `-DQEM_PROJ_DATA=/path/to/proj` | Point PROJ to the directory containing `proj.db`. |
| `-DQEM_PROJ=ON -DQEM_GEOTIFF=ON` | Require GeoTIFF support at configure time. |

For custom CRSs, install PROJ with its headers and database. GeoTIFF support
is enabled automatically when PROJ, libtiff and libgeotiff are available with
their headers. On Ubuntu, install `libproj-dev`, `libtiff-dev` and `libgeotiff-dev`.
The demo hides the GeoTIFF menu entry when this feature is unavailable.

To use the core from another CMake project, add the project directory with
`add_subdirectory` and link your target to `QExtendedMap::Core`.

## Compare two layers

By default, the demo opens Andros Island. Layer A shows OpenStreetMap at 100%
opacity. Layer B overlays a Rasterio GeoTIFF at 50%. Nine sample markers are
evenly spaced along an approximate outline of the east coast traced from the
image. Hover over a marker to see its coordinates. **Back to island** restores
the initial view.

Run `./build/map_demo --offline` to avoid network requests. This mode also
serves as the default when GeoTIFF support is unavailable. It shows synthetic
relief in EPSG:3857 and elevation in EPSG:3395, both at 100% opacity. The two
rasters share a reference point at 60° N, 30° E.

- Select a source in each layer card. The upper card controls the top layer.
  **Swap layers** reverses the order and preserves both layers' settings.
- Adjust each **Opacity** slider independently. At 0%, the demo hides that
  layer and stops selecting new tiles for it.
- **Map features** controls the opacity of the sample features shared by both layers.
- **Map projection** changes the view independently of the source projections.
- **Diagnostics** or `--diagnostics` displays frames presented per second,
  tile counts and mesh preparation times for A and B in milliseconds. The
  timings include time waiting for the worker thread and exclude image loading.
  Qt may stop presenting frames when the view is stationary.

## GeoTIFF

Run `./build/map_demo --geotiff` to view the bundled
[Rasterio sample](https://github.com/rasterio/rasterio/blob/main/tests/data/RGB.byte.tif)
in EPSG:32618 without a basemap. The repository includes the offline file
`examples/RGB.byte.tif` and the [Rasterio license](examples/Rasterio-LICENSE.txt).

To display your own file, select **GeoTIFF · File** in either layer and click
**Open…**. **Fit to map** centers the raster, adjusts the zoom and resets
bearing and tilt. To compare it with a basemap, put the basemap underneath
and reduce the opacity of the top layer.

```qml
import QtQuick
import QExtendedMap

ExtendedMap {
    id: map
    width: 800
    height: 600
    RasterTileLayer {
        source: GeoTiffSource {
            file: "file:///data/example.tif"
            onLoaded: fitToMap(map)
        }
    }
}
```

`GeoTiffSource` accepts local file URLs and `qrc:/` resources. It reads the
file on a worker thread and emits `loaded` on success. Inspect `ready`,
`errorString`, `crs`, `rasterSize` and `center` for the result.

The file must contain a numeric EPSG code and an affine transform. The reader
handles both PixelIsArea and PixelIsPoint registration. The renderer divides
the raster into 512 × 512 pixel tiles and reprojects them into the map view.

The reader uses libtiff to decode the first TIFF image as RGBA and requires
TopLeft orientation. For 8-bit images, it makes a pixel transparent when all
three color channels match the integer `GDAL_NODATA` value. The entire decoded
raster stays in memory. The limits are 33,554,432 pixels total and 16,384 pixels
per side. The reader does not support COG streaming, external georeferencing
files or elevation color mapping.

## Online sources in the demo

The Andros view starts requesting OpenStreetMap tiles at launch. Both layer
menus offer eight public sources that work without API keys when PROJ is
available. The demo uses an HTTP disk cache and links to the map contributors
in accordance with the [OpenStreetMap tile policy](https://operations.osmfoundation.org/policies/tiles/).

If an API key environment variable is unset, empty or contains only whitespace,
the demo omits the `key` or `apikey` parameter.
[Google](https://developers.google.com/maps/documentation/tile/get-api-key) and
[Yandex](https://yandex.com/maps-api/docs/tiles-api/request.html) require
authorization. Set the corresponding variable before launching the demo.
If a server rejects a request, the demo reports the error and keeps the selected source.

| Menu entry | Environment variable | Projection |
| --- | --- | --- |
| OpenStreetMap · No key | None | EPSG:3857 |
| [OpenTopoMap](https://b.opentopomap.org/about) | None | EPSG:3857 |
| [EOX Sentinel-2 · 2020](https://cloudless.eox.at/license-non-commercial) | None | EPSG:3857 |
| [NASA MODIS · 3857](https://nasa-gibs.github.io/gibs-api-docs/access-basics/) | None | EPSG:3857 |
| [OpenRailwayMap](https://wiki.openstreetmap.org/wiki/OpenRailwayMap/API) | None | EPSG:3857 |
| [OpenSeaMap](https://wiki.openseamap.org/wiki/h%3AEn%3AOpenSeaMap_in_Website) | None | EPSG:3857 |
| [OSM Deutschland](https://www.openstreetmap.de/) | None | EPSG:3857 |
| [NASA MODIS · 4326](https://nasa-gibs.github.io/gibs-api-docs/access-advanced-topics/) | None (requires PROJ) | EPSG:4326 |
| Google Maps | `GOOGLE_MAP_TILES_API_KEY` | EPSG:3857 |
| Yandex · Ellipsoid | `YANDEX_TILES_API_KEY` | EPSG:3395 |
| Yandex · Sphere | `YANDEX_TILES_API_KEY` | EPSG:3857 |
| Custom XYZ | `QEM_XYZ_URL` with `{z}`, `{x}`, `{y}` | EPSG:3857 |

To compare projections, select the two NASA MODIS entries. Both show Terra
imagery from June 15, 2024. The EPSG:4326 entry uses the GIBS 250m WMTS
matrix set with 512 × 512 pixel tiles at levels 0–8. It is hidden without PROJ.

For railways over satellite imagery, put OpenRailwayMap above EOX. OpenSeaMap
shows nautical marks, so its transparent overlay can appear empty inland.

EOX 2020 is available for noncommercial use with attribution under CC BY-NC-SA 4.0.
OpenRailwayMap permits light development traffic. Review each provider's fees,
licensing, attribution and data combination rules before using these layers.

The regular tests run offline. To fetch and decode one tile per public source
through Qt, run `QT_QPA_PLATFORM=offscreen QEM_TEST_PUBLIC_TILES=1 ./build/test_quick publicLayers`.

### Google Maps and Yandex

For the [Google Map Tiles API](https://developers.google.com/maps/documentation/tile/roadmap),
the demo creates a roadmap session, renews it based on its expiry time and
obtains attribution from [viewport metadata](https://developers.google.com/maps/documentation/tile/2d-tiles-overview).
The request examples use placeholders for credentials.

```text
POST https://tile.googleapis.com/v1/createSession?key={key}
GET  https://tile.googleapis.com/v1/2dtiles/{z}/{x}/{y}?session={session}&key={key}
```

The [Yandex Tiles API](https://yandex.com/maps-api/docs/tiles-api/request.html)
uses a single endpoint for both projections. For spherical Mercator, replace
`wgs84_mercator` with `web_mercator`.

```text
https://tiles.api-maps.yandex.ru/v1/tiles/?x={x}&y={y}&z={z}&l=map&lang=en_US&projection=wgs84_mercator&apikey={key}
```

The English logo in `examples/yandex.png` comes from the
[Yandex Tiles API logo package](https://yandex.com/maps-api/docs/tiles-api/index.html).
Attribution appears above the map and stays legible when you change tile opacity.
Check [Google's policies](https://developers.google.com/maps/documentation/tile/policies)
and each provider's terms before publishing. These examples grant no rights
to third-party imagery or brands.

### Caching and parent tiles

The built-in Google and Yandex sources disable disk caching and do not retain
tiles in the memory cache after display. For a custom XYZ source, set
`QEM_XYZ_DISK_CACHE=1` only if the provider permits it. Qt stores request URLs
in its disk cache. Leave disk caching off for URLs that contain secrets.

The library defaults to `diskCacheEnabled: false`. Sources that enable disk
caching share a 128 MiB HTTP cache in `QStandardPaths::CacheLocation/qem-tiles`.

With `parentFallback: true` (the default), a pending XYZ tile shows the
corresponding quarter of the tile at `z - 1`. If the parent is missing from
memory, the layer requests it once for all siblings. While waiting, it can
display a cached ancestor up to three levels above the requested tile.
The requested tile replaces the preview as soon as it arrives. On failure,
the layer keeps the preview and emits `tileError`.

Parent fallback works with `memoryCacheEnabled: false`. Set `parentFallback: false`
to avoid additional requests. Explicit WMTS matrices disable this feature.
Use `map.baseLayer` to access the base layer and each additional layer's
`opacity` and `visible` properties to control it separately.

## Perspective camera

Run `./build/map_demo --perspective --utm` to compare Web Mercator and UTM
with a bearing of 26° and a tilt of 42°. Omit `--utm` when building without PROJ.

| Control | Action |
| --- | --- |
| Left-drag | Pan while keeping the grabbed location under the cursor |
| Right-drag horizontally | Rotate |
| Right-drag vertically | Tilt |
| Mouse wheel | Zoom around the cursor |
| **Perspective** / **Top view** | Apply the camera preset or reset both angles |

All layers share a camera. Set the camera angles on the map in QML.

```qml
ExtendedMap {
    anchors.fill: parent
    center: QtPositioning.coordinate(60, 30)
    zoomLevel: 10
    bearing: 26
    tilt: 42
    source: MbTilesSource { file: "file:///data/region.mbtiles" }
}
```

`bearing` is measured clockwise from north and normalized to [0°, 360°).
`tilt` is measured from the vertical and clamped to 0–60°. The vertical field
of view is fixed at 45°. The map is a flat plane without terrain elevation.
Lines, polygons and circles follow the perspective transform. Markers keep
their screen size and orientation. For points behind the camera,
`fromCoordinate` returns an invalid result. Near a coverage limit, latitude
clamping may prevent the camera from keeping the cursor anchored.

## Map projections with PROJ

**Map projection** offers EPSG:3857 and EPSG:3395. With PROJ enabled, the
Andros demo also offers EPSG:32618 (UTM zone 18N). Run `./build/map_demo --utm`
to open EPSG:32636 at 60° N, 30° E on the western edge of UTM zone 36N.

```qml
ExtendedMap {
    anchors.fill: parent
    center: QtPositioning.coordinate(60, 30)
    zoomLevel: 10
    crs: "EPSG:32636"
    baseResolution: 78271.516964
    onCrsError: message => console.warn(message)
    source: MbTilesSource {
        file: "file:///data/region.mbtiles"
        maximumZoomLevel: 16
    }
}
```

A nonempty `crs` takes precedence over `projection`. Set `crs` to an empty
string to return to the built-in projection. If the CRS is unknown or the
current center cannot be projected, the map retains its previous projection
and emits `crsError`. Choose a center within the CRS's area of use.

[PROJ](https://proj.org/en/stable/development/quickstart.html) normalizes axes
to X, Y order, which means longitude then latitude for geographic coordinates.
Pass latitude first when constructing a `QGeoCoordinate`.

For custom projections, `baseResolution` sets the number of CRS units per
logical pixel at zoom level 0. The default is 156543.033928 for a metric CRS.
The demo halves this value to approximate the Mercator scale at 60° N.
For EPSG:4326, use `360 / 256` degrees per pixel. Custom projections disable
horizontal world repetition.

### Local MBTiles

Set `MbTilesSource.file` to a local URL. The reader opens SQLite in read-only
mode, retrieves `tile_data` from the `tiles` table or view and converts XYZ
rows to TMS rows using `2^z − 1 − y`. It supports raster formats that Qt can
decode, including PNG and JPEG. Set the maximum zoom level for your archive.
The reader does not support vector PBF, automatic configuration from metadata
or archive creation. Read and decode errors trigger `tileError`.

### WMTS 1.0.0

Pass a service URL or XML file URL to `loadCapabilities` to read a
GetCapabilities document asynchronously. If you omit `layer` and `matrixSet`,
the reader selects the first compatible pair. It uses ResourceURL for REST
and the GetTile endpoint for KVP. Levels are sorted by decreasing map units
per pixel, from coarse to fine.

The reader handles EPSG:4326 in latitude–longitude order, CRS84 and projected
EPSG systems with X/Y axes in meters. It ignores TileMatrixSetLimits,
nonstandard axes and additional service dimensions.

```qml
RasterTileLayer {
    source: WmtsTileSource {
        layer: "land"
        Component.onCompleted: loadCapabilities("https://tiles.example.org/wmts")
        onCapabilitiesError: message => console.warn(message)
    }
}
```

You can also configure a source manually. This example defines two rectangular
matrices in degrees. Replace the URL, identifiers and grid parameters with
those of your service.

```qml
RasterTileLayer {
    source: WmtsTileSource {
        urlTemplate: "https://tiles.example.org/wmts"
        layer: "land"
        matrixSet: "geographic"
        style: "default"
        format: "image/png"
        crs: "EPSG:4326"
        matrices: [
            { id: "L0", originX: -180, originY: 90,
              resolution: 180 / 256, columns: 2, rows: 1 },
            { id: "L1", originX: -180, originY: 90,
              resolution: 90 / 256, columns: 4, rows: 2 }
        ]
    }
}
```

- A base URL produces a GetTile KVP request. For REST, use a template with
  `{TileMatrix}`, `{TileRow}` and `{TileCol}`. Optional placeholders include
  `{TileMatrixSet}`, `{Layer}` and `{Style}`.
- List matrices in map zoom order, starting at zero. Each `id` identifies a
  matrix in requests. Above the last level, the renderer enlarges its tiles.
- `originX` and `originY` specify the northwest corner in normalized X, Y order.
  Set `resolution` in CRS units per pixel. Override `resolutionY`, `tileWidth`
  and `tileHeight` as needed. Tiles default to 256 × 256 pixels.
- Leaving both `crs` and `matrices` empty selects the standard XYZ grid with
  numeric identifiers. If you provide a `crs`, also specify the matrices.
  The source CRS is independent of the view CRS.

### Offscreen tiles while panning

Each raster layer requests visible tiles first, then a margin on all four
sides. For XYZ, the margin is 256 logical pixels at integer zoom levels and
grows with fractional zoom. Explicit WMTS grids use the matrix tile size.
The tile counter includes the margin.

During rotation, both the OpenGL mesh and the software frame include the
margin. When tilted, the upper margin is limited to half the distance to the
horizon. If the buffered mesh exceeds 512 tiles, the layer rebuilds it for
the visible area alone.

### Adaptive mesh

For rotation, tilt, custom CRSs and explicit WMTS matrices, a worker thread
maps screen grid vertices to tile coordinates. When the CRSs match, it uses
the projected coordinates directly.

The algorithm checks the midpoints of the edges and diagonal. It splits a
cell into four if the deviation from linear interpolation exceeds 0.2 source
pixels on either axis or a side exceeds 96 logical pixels. Subdivision stops
at depth 16 or a cell size of one screen pixel. The error threshold applies
only to sampled points. Other parts of the image may have larger errors.

The renderer clips triangles at tile boundaries. With hardware acceleration,
Qt Quick uses one textured `QSGGeometryNode` per tile with linear filtering.
With `QT_QUICK_BACKEND=software`, the CPU rasterizes the same mesh using
nearest-neighbor sampling. While the camera moves, the renderer transforms
the previous frame until the next mesh is ready. Missing tiles without a
preview and areas outside coverage are transparent. If the visible mesh
requires more than 512 tiles per layer per frame, the layer emits `tileError`.
Check the matrix levels and resolutions.

## Map features

Place map features directly inside `ExtendedMap`. Use WGS84 coordinates in
degrees. Marker dimensions, anchor offsets and line widths are in logical
pixels. Circle radii are in meters.

```qml
MapQuickItem {
    coordinate: QtPositioning.coordinate(60, 30)
    anchorPoint: Qt.point(8, 8)
    sourceItem: Rectangle {
        width: 16; height: 16; radius: 8
        color: "red"
    }
}

MapPolyline {
    path: [QtPositioning.coordinate(60, 30),
           QtPositioning.coordinate(60.05, 30.1)]
    line.color: "#29469a"
    line.width: 4
}

MapPolygon {
    path: [QtPositioning.coordinate(60, 30),
           QtPositioning.coordinate(60.05, 30.1),
           QtPositioning.coordinate(60, 30.1)]
    color: "#44bd6505"
    border.color: "#ab580b"
    border.width: 2
}

MapCircle {
    center: QtPositioning.coordinate(60, 30)
    radius: 3900
    color: "#304253b5"
    border.width: 0
}
```

- Markers keep their screen size and attach to the nearest copy of the world.
- Lines and polygons connect vertices with straight segments in the map plane,
  taking the shortest longitude interval. Polygons close automatically and
  support a single outer ring without holes. Empty or invalid paths hide the feature.
- Circles use `QGeoCoordinate::atDistanceAndAzimuth` to calculate points on a
  sphere before projecting them. Circles containing a pole or with a radius
  of zero or less are hidden.
- Shapes use `QQuickPaintedItem` and restrict painting to the visible area.
  Markers accept any Qt Quick visual item. The `z` property and declaration
  order determine stacking.

## Connect an XYZ source

Link your application to `QExtendedMap` and `QExtendedMapplugin`. For static
registration, see `Q_IMPORT_QML_PLUGIN` in [examples/main.cpp](examples/main.cpp).
Replace the template URL with your own tile server.

```qml
import QtQuick
import QtPositioning
import QExtendedMap

ExtendedMap {
    anchors.fill: parent
    center: QtPositioning.coordinate(60, 30)
    zoomLevel: 10
    source: XyzTileSource {
        projection: XyzTileSource.EllipsoidalMercator
        urlTemplate: "https://tiles.example.org/{z}/{x}/{y}.png"
        maximumZoomLevel: 19
    }
    onTileError: (url, message) => console.warn(url, message)
}
```

## Multiple raster layers

Set the view projection with `ExtendedMap.projection`. If you omit it, the map
uses the projection of the base `source`, falling back to Web Mercator when
there is no base source. Each additional layer must be a direct child of the
map. Its source defines its own projection without changing the view.

```qml
import QtQuick
import QtPositioning
import QExtendedMap

ExtendedMap {
    anchors.fill: parent
    center: QtPositioning.coordinate(60, 30)
    zoomLevel: 10
    projection: XyzTileSource.WebMercator
    source: XyzTileSource {
        projection: XyzTileSource.WebMercator
        urlTemplate: "https://base.example.org/{z}/{x}/{y}.png"
    }

    RasterTileLayer {
        z: 0
        opacity: 0.6
        source: XyzTileSource {
            projection: XyzTileSource.EllipsoidalMercator
            urlTemplate: "https://overlay.example.org/{z}/{x}/{y}.png"
        }
        onTileError: (url, message) => console.warn(url, message)
    }
}
```

- The base layer has `z: -1`. Declaration order breaks ties between layers
  with the same `z`. Use `opacity` to blend layers and `visible: false` to
  suspend tile selection. Each additional layer emits its own `tileError`.
- The default square XYZ grid has `2^z` tiles along each axis, 256 logical
  pixels per tile and a northwest origin. X wraps across the antimeridian.
  The base source determines the maximum map zoom, which defaults to 24
  without a base source. Above an additional source's `maximumZoomLevel`,
  the renderer enlarges tiles from its highest available level.
- Each layer supports up to six concurrent jobs, background decoding and a
  32 MiB memory cache in addition to the visible tiles. Enable disk caching
  separately.
- At zero bearing and tilt, standard grids use a fast path between EPSG:3857
  and EPSG:3395 in either direction. Matching projections use one rectangle
  per tile. When projections differ, only Y changes. The algorithm checks
  linear interpolation at one quarter, one half and three quarters of the
  strip height. It bisects the strip if the deviation exceeds 0.125 logical
  pixels, up to 16 levels deep. Strips from the same tile share a texture.
  This threshold excludes source raster errors and rendering roundoff.

## Check the Mercator offset

Run `./build/compare_projections` to compare both Mercator models on the same
square grid. It uses a northwest origin, a world width of 2π × 6,378,137 meters
and 256 × 256 pixel tiles. At zoom 10 and 60° N, EPSG:3857 selects row 297
and EPSG:3395 selects row 298. The screen Y offset is +242.287 pixels.
At the equator it is zero. Actual offsets depend on the provider's grid.

## Coordinates and boundaries

- `QGeoCoordinate` stores WGS84 latitude and longitude in degrees. The map
  ignores altitude.
- `MapProjection` converts between geographic and projected coordinates.
  `Mercator::Model::Web` uses the EPSG:3857 formulas and `Ellipsoidal` uses
  EPSG:3395. X increases eastward and Y northward, both in meters. The poles
  are excluded. Each source defines its own coverage independently of the
  projection formulas. On failure, `forward` returns `std::nullopt` and
  `inverse` returns an invalid `QGeoCoordinate`.
- `MapTransform` stores a camera snapshot. Before tilt, the resolution is
  `baseResolution / 2^zoomLevel`. The screen origin is at the top left and
  coordinates use logical pixels. `bearing` is measured clockwise from north.
  `fromCoordinate` selects the nearest world copy. `projectedToScreen`
  preserves the supplied copy. Offscreen coordinates remain unclipped.
- `TileMatrix` describes one source level. Columns increase to the right and
  rows increase downward. Each tile includes its north and west edges and
  excludes its south and east edges. `bounds` returns a rectangle with minimum
  X and Y and positive dimensions. The matrix does not wrap indices automatically.

## Different source and camera projections

To find the tile under a screen point, convert the point to WGS84 with
`view.toCoordinate`, project it into the source CRS with `source.forward`
and pass the result to `grid.tileAt`. To display a point from the tile,
apply `source.inverse` followed by `view.fromCoordinate`. Check each result
before continuing.

The `sourceAndView` test demonstrates the conversion at the map center.
The `httpTiles` test checks row numbers in HTTP requests using a local server
without contacting external providers.

See [LICENSE](LICENSE) for the project license.
