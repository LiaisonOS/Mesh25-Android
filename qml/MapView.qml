// Mesh25 Android — slippy-map view. Tiles come from the "osm" image provider
// (cache-first, online fallback). Stations plot at their beacon grid; my own
// marker uses the live GPS fix. Author: Sylvain Deguire (VA2OPS).
import QtQuick
import Mesh25App

Item {
    id: map
    property var sta
    signal closed()

    // Viewport state (Web-Mercator). zoom is fractional for smooth pinch;
    // tiles render at the nearest integer level and scale to fit.
    property real centerLat: 45.5
    property real centerLon: -73.6
    property real zoom: 12
    property var  selected: null          // tapped pin → info card

    readonly property color accent: "#A3E635"
    readonly property color call:   "#5CC8E8"

    Component.onCompleted: if (sta && sta.hasPos) {
        centerLat = sta.myLat; centerLon = sta.myLon; zoom = 13
    }

    // ---- projection helpers ----
    function mercY(lat) {
        var r = lat * Math.PI / 180;
        return (1 - Math.log(Math.tan(r) + 1 / Math.cos(r)) / Math.PI) / 2;
    }
    // screen x/y of a lon/lat (deps passed as args so bindings re-evaluate).
    function proj(lon, lat, cLon, cLat, z, w, h) {
        var n = Math.pow(2, z) * 256;
        return { x: ((lon - cLon) / 360) * n + w / 2,
                 y: (mercY(lat) - mercY(cLat)) * n + h / 2 };
    }
    function lonAtPx(px, cLon, z, w) {
        var n = Math.pow(2, z) * 256;
        return cLon + (px - w / 2) / n * 360;
    }
    function latAtPx(py, cLat, z, h) {
        var n = Math.pow(2, z) * 256;
        var yWorld = mercY(cLat) * n + (py - h / 2);
        var g = Math.PI * (1 - 2 * yWorld / n);
        return Math.atan(Math.sinh(g)) * 180 / Math.PI;
    }
    function tilesFor(cLat, cLon, z, w, h) {
        var tz = Math.round(z);
        var n = Math.pow(2, tz);
        var cx = (cLon + 180) / 360 * n;
        var cy = mercY(cLat) * n;
        var tilePx = 256 * Math.pow(2, z - tz);
        var halfW = (w / 2) / tilePx + 1, halfH = (h / 2) / tilePx + 1;
        var x0 = Math.floor(cx - halfW), x1 = Math.floor(cx + halfW);
        var y0 = Math.floor(cy - halfH), y1 = Math.floor(cy + halfH);
        var arr = [];
        for (var ty = y0; ty <= y1; ty++) {
            if (ty < 0 || ty >= n) continue;
            for (var tx = x0; tx <= x1; tx++) {
                var wx = ((tx % n) + n) % n;
                arr.push({ sx: (tx - cx) * tilePx + w / 2,
                           sy: (ty - cy) * tilePx + h / 2,
                           px: tilePx,
                           src: "image://osm/" + tz + "/" + wx + "/" + ty });
            }
        }
        return arr;
    }
    function clampZoom(z) { return Math.max(3, Math.min(19, z)); }

    Rectangle { anchors.fill: parent; color: "#aad3df" }   // sea, under tiles

    // ---- tile layer ----
    Repeater {
        model: map.tilesFor(map.centerLat, map.centerLon, map.zoom, map.width, map.height)
        delegate: Image {
            required property var modelData
            x: modelData.sx; y: modelData.sy
            width: modelData.px; height: modelData.px
            source: modelData.src
            asynchronous: true; cache: true
            smooth: true
        }
    }

    // ---- pan & zoom ----
    DragHandler {
        target: null
        property real gLat; property real gLon
        onActiveChanged: if (active) { gLat = map.centerLat; gLon = map.centerLon }
        onTranslationChanged: {
            var n = Math.pow(2, map.zoom) * 256;
            map.centerLon = gLon - translation.x / n * 360;
            var cyPx = map.mercY(gLat) * n - translation.y;
            var g = Math.PI * (1 - 2 * cyPx / n);
            map.centerLat = Math.atan(Math.sinh(g)) * 180 / Math.PI;
        }
    }
    PinchHandler {
        target: null
        property real z0
        onActiveChanged: if (active) z0 = map.zoom
        onActiveScaleChanged: map.zoom = map.clampZoom(z0 + Math.log(activeScale) / Math.LN2)
    }
    TapHandler {
        acceptedButtons: Qt.LeftButton
        onDoubleTapped: map.zoom = map.clampZoom(map.zoom + 1)
    }

    // ---- station markers ----
    Repeater {
        model: map.sta ? map.sta.stationPins : []
        delegate: Item {
            required property var modelData
            // 60x70 tap target; the pin's tip sits at local (30,62), which is
            // placed exactly on the station's coordinate.
            width: 60; height: 70
            x: map.proj(modelData.lon, modelData.lat, map.centerLon, map.centerLat,
                        map.zoom, map.width, map.height).x - 30
            y: map.proj(modelData.lon, modelData.lat, map.centerLon, map.centerLat,
                        map.zoom, map.width, map.height).y - 62
            Pin { x: 30; y: 62; pinColor: map.call; label: modelData.call }
            TapHandler { onTapped: map.selected = modelData }
        }
    }

    // ---- my position ----
    Item {
        visible: map.sta && map.sta.hasPos
        property real lat: map.sta ? map.sta.myLat : 0
        property real lon: map.sta ? map.sta.myLon : 0
        width: 60; height: 70
        x: map.proj(lon, lat, map.centerLon, map.centerLat, map.zoom, map.width, map.height).x - 30
        y: map.proj(lon, lat, map.centerLon, map.centerLat, map.zoom, map.width, map.height).y - 62
        Pin { x: 30; y: 62; pinColor: map.accent; me: true; label: "ME" }
    }


    // ---- attribution (required for OSM) ----
    Rectangle {
        anchors.right: parent.right; anchors.bottom: parent.bottom
        color: "#99ffffff"; width: attr.width + 10; height: attr.height + 4
        Text { id: attr; anchors.centerIn: parent; text: "© OpenStreetMap"
               color: "#222"; font.pixelSize: 10 }
    }

    // Teardrop pushpin. Its TIP is at local (0,0); head + optional label sit
    // above it, so the container positions (0,0) on the exact coordinate.
    component Pin: Item {
        property color pinColor: "#5CC8E8"
        property string label: ""
        property bool me: false
        Rectangle {                                   // tail (rotated square)
            width: 12; height: 12; radius: 2; rotation: 45
            x: -6; y: -12
            color: pinColor; border.color: "#ffffff"; border.width: 2
        }
        Rectangle {                                   // head (drawn over tail top)
            width: 24; height: 24; radius: 12
            x: -12; y: -34
            color: pinColor; border.color: "#ffffff"; border.width: 2
            Rectangle { anchors.centerIn: parent; visible: me
                        width: 9; height: 9; radius: 4.5; color: "#ffffff" }
        }
        Rectangle {                                   // label chip
            visible: label !== ""
            x: -width / 2; y: -58
            width: t.width + 8; height: t.height + 4; radius: 3; color: "#cc14161A"
            Text { id: t; anchors.centerIn: parent; text: label
                   color: "#ffffff"; font.pixelSize: 11; font.bold: true }
        }
    }

    // ---- controls ----
    component RoundBtn: Rectangle {
        property alias glyph: g.text
        signal clicked()
        width: 46; height: 46; radius: 23
        color: tap.pressed ? "#d9222a2e" : "#cc14161A"
        border.color: map.accent; border.width: 1
        Text { id: g; anchors.centerIn: parent; color: map.accent
               font.pixelSize: g.text.length > 1 ? 15 : 24; font.bold: true }
        TapHandler { id: tap; onTapped: parent.clicked() }
    }

    Column {
        anchors.right: parent.right; anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        RoundBtn { glyph: "+"; onClicked: map.zoom = map.clampZoom(map.zoom + 1) }
        RoundBtn { glyph: "-"; onClicked: map.zoom = map.clampZoom(map.zoom - 1) }
        RoundBtn {
            glyph: "ME"                                  // centre-on-me (GPS)
            onClicked: if (map.sta && map.sta.hasFix) {
                map.centerLat = map.sta.myLat; map.centerLon = map.sta.myLon;
            }
        }
    }

    // Close (back to the app) — top-right, clear of the left edge-swipe area.
    RoundBtn {
        glyph: "X"
        anchors.right: parent.right; anchors.top: parent.top
        anchors.rightMargin: 12; anchors.topMargin: 12
        onClicked: map.closed()
    }

    // ---- selected-station info card ----
    Rectangle {
        visible: map.selected !== null
        anchors.left: parent.left; anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 10
        height: 84; radius: 10
        color: "#f2eef1f4"; border.color: "#d3d8de"
        Column {
            anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 14; spacing: 3
            Text { text: map.selected ? map.selected.call : ""
                   color: "#0e7490"; font.bold: true; font.pixelSize: 17 }
            Text { text: map.selected ? (map.selected.grid
                         + (map.selected.comment ? "  ·  " + map.selected.comment : "")) : ""
                   color: "#5b636c"; font.pixelSize: 13 }
        }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            anchors.rightMargin: 12; spacing: 8
            Rectangle {
                width: 70; height: 40; radius: 6; color: map.accent
                Text { anchors.centerIn: parent; text: "DM"; color: "#14161A"
                       font.bold: true; font.pixelSize: 15 }
                TapHandler { onTapped: if (map.selected && map.sta) {
                    map.sta.openDm(map.selected.call); map.closed() } }
            }
            Rectangle {
                width: 40; height: 40; radius: 6; color: "transparent"; border.color: "#b9c0c8"
                Text { anchors.centerIn: parent; text: "X"; color: "#5b636c"
                       font.bold: true; font.pixelSize: 16 }
                TapHandler { onTapped: map.selected = null }
            }
        }
    }
}
