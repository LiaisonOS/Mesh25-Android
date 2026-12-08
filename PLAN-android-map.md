# Mesh25 Android — Map (APRS replacement)

Goal: see where every station is. Each heard station plots at its beacon grid
(cell centre, ~5 km); my own marker uses the live GPS fix (exact). This is the
payoff for the GPS beacons — a live situational map, no dummy APRS network.

## Tiles — online with a persistent cache (operator's model)
Phones are mostly on the internet, so: **cache-first, online fallback, save for
next time.** A tile request looks in the on-disk cache; if the PNG is there it
is used; if not it is fetched from OSM and written to the cache. Fully offline
once a region has been browsed. Same OSM URL + User-Agent as the desktop map,
so a Linux-built cache can later be copied onto the phone to pre-seed it.

- Tile source: `https://tile.openstreetmap.org/{z}/{x}/{y}.png`
- User-Agent: `Mesh25-LiaisonOS/1.2 (+https://liaisonos.com)` (honest; no PII)
- Cache dir: `<CacheLocation>/tiles/osm/<z>/<x>/<y>.png`
- Cached tiles never expire (match desktop rule): the fetcher only ADDS.

## Pieces
- **TileProvider** (C++, `QQuickAsyncImageProvider`, id `osm`): id = "z/x/y".
  Cache hit → load & finish. Miss → async GET, save, finish. Network failure →
  blank tile (map shows what the cache holds). GUI thread, non-blocking NAM.
- **Station** exposes map data to QML:
  - `stationPins` (QVariantList of {call,lat,lon,grid,comment}) from the roster
    grids via `Geo::gridToLatLon`; NOTIFY rosterChanged.
  - `myLat`/`myLon` (+ existing `hasFix`); NOTIFY positionChanged.
- **MapView.qml**: slippy tile grid (Web-Mercator), drag to pan, +/- & pinch
  zoom, "centre on me", markers (me = lime, stations = cyan) with labels, tap a
  marker → info card (call · grid · comment) + DM button. © OpenStreetMap.
- **Main.qml**: a "Map" action in the left drawer opens MapView full-screen
  (Loader overlay); MapView emits `closed()`.
- **CMake**: add Qt6::Network + the provider source + MapView.qml.
- **Manifest**: INTERNET already present.

## Later (phase 2)
- Import a desktop-built tile cache / region pack onto the phone to pre-seed.
- Range rings + bearing from my fix; tap-to-measure; track trails.
- Smooth fractional-zoom tile scaling.
