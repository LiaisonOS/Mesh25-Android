import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Mesh25App

ApplicationWindow {
    id: win
    visible: true
    title: "Mesh25"
    color: "#14161A"

    readonly property color accent: "#A3E635"   // lime green — interactive accent/highlight
    readonly property color muted: "#9aa0a8"
    readonly property color green: "#4ade80"    // reserved for STATUS (connected, GPS fix)
    readonly property color call: "#5CC8E8"     // callsigns / identities — pairs with lime
    readonly property color txt: "#e8e8e8"

    // Light drawers (contrast against the dark main view).
    readonly property color drawerBg:   "#eef1f4"   // light panel
    readonly property color drawerInk:  "#1b1e23"   // primary text on light
    readonly property color drawerSub:  "#5b636c"   // secondary text on light
    readonly property color drawerHead: "#3f6212"   // deep lime — headings on light
    readonly property color drawerCall: "#0e7490"   // callsign on light
    readonly property color drawerCard: "#ffffff"   // list row / input surface
    readonly property color drawerLine: "#d3d8de"   // dividers / borders on light

    Station { id: station }

    property bool mapOpen: false
    property bool keysOpen: false
    property bool mailOpen: false
    property string composeTo: ""        // when set, Mail opens straight into compose to this call
    readonly property bool overlayOpen: mapOpen || keysOpen || mailOpen

    // Dark-theme text field (Basic style draws white → invisible otherwise).
    component Field: TextField {
        color: win.txt
        placeholderTextColor: win.muted
        selectByMouse: true
        background: Rectangle {
            color: "#1e2228"; radius: 3
            border.color: parent.activeFocus ? win.accent : "#555"
        }
    }
    component Divider: Rectangle { Layout.fillWidth: true; height: 1; color: "#333" }

    // Light-drawer variants: dark text on a white input / light divider.
    component FieldL: TextField {
        color: win.drawerInk
        placeholderTextColor: win.drawerSub
        selectByMouse: true
        background: Rectangle {
            color: win.drawerCard; radius: 3
            border.color: parent.activeFocus ? win.drawerHead : "#b9c0c8"
        }
    }
    component DividerL: Rectangle { Layout.fillWidth: true; height: 1; color: win.drawerLine }

    // Light-drawer labelled toggle (lime when on).
    component ToggleRow: RowLayout {
        id: tr
        property string label
        property bool on: false
        signal toggled()
        Layout.fillWidth: true
        Text { text: tr.label; color: win.drawerInk; font.pixelSize: 14; Layout.fillWidth: true }
        Rectangle {
            id: track; width: 46; height: 26; radius: 13
            color: tr.on ? win.accent : "#c4cad1"
            Rectangle {
                width: 20; height: 20; radius: 10; color: "#ffffff"
                anchors.verticalCenter: parent.verticalCenter
                x: tr.on ? track.width - width - 3 : 3
                Behavior on x { NumberAnimation { duration: 120 } }
            }
            TapHandler { onTapped: tr.toggled() }
        }
    }

    // Lime-green filled action button (dark bold label); grey when disabled.
    component AccentBtn: Button {
        padding: 9
        contentItem: Text {
            text: parent.text
            color: parent.enabled ? "#14161A" : "#8a9099"; font.bold: true; font.pixelSize: 14
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 6
            color: !parent.enabled ? "#ced4da" : (parent.down ? "#8fcc2e" : win.accent)
        }
    }
    // Hamburger: three bars drawn as rectangles (no glyph/font dependency).
    component BurgerBtn: Button {
        implicitWidth: 42; implicitHeight: 36
        background: Rectangle { radius: 6; color: parent.down ? "#22262c" : "transparent" }
        contentItem: Item {
            Column {
                anchors.centerIn: parent
                spacing: 4
                Repeater {
                    model: 3
                    Rectangle { width: 22; height: 2.5; radius: 1.5; color: win.accent }
                }
            }
        }
    }
    // Flat icon button (accent glyph, transparent) for the hamburger.
    component IconBtn: Button {
        padding: 6
        contentItem: Text {
            text: parent.text; color: win.accent; font.pixelSize: 20
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle { radius: 6; color: parent.down ? "#22262c" : "transparent" }
    }

    // ---- Hamburger drawer: the occasional controls live here ----
    Drawer {
        id: menu
        edge: Qt.LeftEdge
        dragMargin: win.overlayOpen ? 0 : Qt.styleHints.startDragDistance   // no edge-swipe under the map
        width: Math.min(win.width * 0.85, 340)
        height: win.height
        background: Rectangle { color: win.drawerBg }

        Flickable {
            anchors.fill: parent
            anchors.margins: 14
            contentWidth: width
            contentHeight: menuCol.implicitHeight
            clip: true
            flickableDirection: Flickable.VerticalFlick
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
            id: menuCol
            width: parent.width
            spacing: 10

            Text { text: "Station"; color: win.drawerHead; font.bold: true; font.pixelSize: 15 }
            FieldL {
                id: callField; Layout.fillWidth: true
                text: station.callsign === "N0CALL" ? "" : station.callsign
                placeholderText: "Callsign (e.g. VA2OPS-7)"
            }
            FieldL {
                id: gridField; Layout.fillWidth: true
                text: station.grid
                placeholderText: "Grid (e.g. FN35)"
            }
            AccentBtn {
                Layout.fillWidth: true; text: "Set identity"
                onClicked: station.setIdentity(callField.text, gridField.text)
            }
            AccentBtn {
                Layout.fillWidth: true; text: "Keys"
                onClicked: { win.keysOpen = true; menu.close() }
            }

            DividerL {}
            Text { text: "Radio"; color: win.drawerHead; font.bold: true; font.pixelSize: 15 }
            RowLayout {
                Layout.fillWidth: true
                AccentBtn {
                    text: station.scanning ? "Scanning…" : "Scan"
                    enabled: !station.scanning && !station.connected
                    onClicked: station.scan()
                }
                AccentBtn {
                    text: "Disconnect"; visible: station.connected
                    onClicked: { station.disconnectTnc(); menu.close() }
                }
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, 200)
                visible: !station.connected
                clip: true
                model: station.devices
                delegate: Rectangle {
                    required property string modelData
                    width: ListView.view.width; height: 42
                    color: win.drawerCard; border.color: win.drawerLine; radius: 4
                    Text {
                        anchors.fill: parent; anchors.leftMargin: 10
                        verticalAlignment: Text.AlignVCenter; color: win.drawerInk; font.pixelSize: 14
                        text: modelData.split("\u0001")[0] + "  " + modelData.split("\u0001")[1]
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: { station.connectTo(parent.modelData.split("\u0001")[1]); menu.close() }
                    }
                }
            }

            DividerL {}
            Text { text: "Position"; color: win.drawerHead; font.bold: true; font.pixelSize: 15 }
            Text {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: station.position
                color: station.hasFix ? "#15803d" : win.drawerSub; font.pixelSize: 13
            }

            DividerL {}
            Text { text: "Beacon"; color: win.drawerHead; font.bold: true; font.pixelSize: 15 }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    Layout.fillWidth: true
                    enabled: station.txAllowed || station.autoBeacon
                    text: station.autoBeacon
                          ? ("Auto ON · every " + station.beaconMinutes + " min")
                          : "Auto-beacon OFF"
                    contentItem: Text {
                        text: parent.text
                        color: station.autoBeacon ? "#14161A" : win.drawerInk
                        font.bold: true; font.pixelSize: 14
                        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: 6; color: station.autoBeacon ? win.accent
                                        : (parent.enabled ? "#dbe0e6" : "#e7eaee")
                        border.color: win.drawerLine
                    }
                    onClicked: station.setAutoBeacon(!station.autoBeacon,
                        intervalField.text.length ? parseInt(intervalField.text) : 10)
                }
                FieldL {
                    id: intervalField; Layout.preferredWidth: 64
                    text: station.beaconMinutes
                    inputMethodHints: Qt.ImhDigitsOnly
                    horizontalAlignment: Text.AlignHCenter
                }
            }
            AccentBtn {
                Layout.fillWidth: true; text: "Beacon now"
                enabled: station.connected && station.txAllowed
                onClicked: { station.beaconNow(); menu.close() }
            }
            ToggleRow { label: "Beacon on connect"; on: station.beaconAtStartup
                        onToggled: station.beaconAtStartup = !station.beaconAtStartup }

            DividerL {}
            Text { text: "Notifications"; color: win.drawerHead; font.bold: true; font.pixelSize: 15 }
            ToggleRow { label: "Direct messages"; on: station.notifyDm
                        onToggled: station.notifyDm = !station.notifyDm }
            ToggleRow { label: "Rooms";           on: station.notifyRoom
                        onToggled: station.notifyRoom = !station.notifyRoom }
            ToggleRow { label: "Email";           on: station.notifyMail
                        onToggled: station.notifyMail = !station.notifyMail }
            ToggleRow { label: "Beacons";         on: station.notifyBeacon
                        onToggled: station.notifyBeacon = !station.notifyBeacon }

            DividerL {}
            Text { text: "ATAK / TAK"; color: win.drawerHead; font.bold: true; font.pixelSize: 15 }
            ToggleRow { label: "Send stations to ATAK"; on: station.cotEnabled
                        onToggled: station.cotEnabled = !station.cotEnabled }
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                FieldL {
                    Layout.fillWidth: true
                    text: station.cotHost; placeholderText: "ATAK host (127.0.0.1)"
                    onEditingFinished: station.cotHost = text
                }
                FieldL {
                    Layout.preferredWidth: 72
                    text: station.cotPort; placeholderText: "Port"
                    inputMethodHints: Qt.ImhDigitsOnly
                    onEditingFinished: station.cotPort = parseInt(text) || 4242
                }
            }
            Text {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "Shows every heard station on the ATAK map (local IP only — "
                    + "nothing goes on the air). Add a UDP input in ATAK on this port."
                color: win.drawerSub; font.pixelSize: 11
            }
            ToggleRow { label: "Receive ATAK chat → RF"; on: station.cotInbound
                        onToggled: station.cotInbound = !station.cotInbound }
            Text {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "Relays ATAK GeoChat onto the air as signed chat to \"CQ\" "
                    + "(rate-limited, text only). In ATAK add a UDP output (XML/CoT) "
                    + "to 127.0.0.1:4243."
                color: win.drawerSub; font.pixelSize: 11
            }

            DividerL {}
            AccentBtn {
                Layout.fillWidth: true; text: "Test notification"
                onClicked: { station.testNotify(); menu.close() }
            }
            AccentBtn {
                Layout.fillWidth: true; text: "Allow background"
                onClicked: { station.allowBackground(); menu.close() }
            }
            AccentBtn {
                Layout.fillWidth: true; text: "Email"
                onClicked: { win.composeTo = ""; win.mailOpen = true; menu.close() }
            }
            }   // ColumnLayout
        }       // Flickable
    }

    // ---- Right drawer: stations on air (can be many → its own scrollable panel) ----
    Drawer {
        id: stationsDrawer
        edge: Qt.RightEdge
        dragMargin: win.overlayOpen ? 0 : Qt.styleHints.startDragDistance   // no edge-swipe under the map
        width: Math.min(win.width * 0.85, 360)
        height: win.height
        background: Rectangle { color: win.drawerBg }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 8
            Text {
                text: "Stations on air (" + station.roster.length + ")"
                color: win.drawerHead; font.bold: true; font.pixelSize: 16
            }
            AccentBtn {
                Layout.fillWidth: true; text: "Open map"
                onClicked: { win.mapOpen = true; stationsDrawer.close() }
            }
            DividerL {}
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: station.roster
                spacing: 2
                delegate: Rectangle {
                    id: rosterItem
                    required property string modelData
                    width: ListView.view.width
                    height: 48
                    color: win.drawerCard
                    border.color: win.drawerLine
                    radius: 4
                    property string rosterCall: modelData.split("\u0001")[0]
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left; anchors.right: actions.left
                        anchors.leftMargin: 10; anchors.rightMargin: 8
                        spacing: 2
                        Text {
                            text: rosterItem.rosterCall
                            color: win.drawerCall; font.bold: true; font.pixelSize: 15
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            color: win.drawerSub; font.pixelSize: 12
                            text: {
                                var p = modelData.split("\u0001");
                                return (p[1] || "") + (p[2] ? "  ·  " + p[2] : "");
                            }
                        }
                    }
                    Row {
                        id: actions
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        anchors.rightMargin: 8; spacing: 6
                        // Chat (DM) — cyan, like a callsign/identity.
                        Rectangle {
                            width: 54; height: 34; radius: 6
                            color: chatTap.pressed ? "#dbe0e6" : "transparent"
                            border.color: win.drawerCall
                            Text { anchors.centerIn: parent; text: "Chat"; color: win.drawerCall
                                   font.bold: true; font.pixelSize: 13 }
                            TapHandler { id: chatTap; onTapped: {
                                station.openDm(rosterItem.rosterCall); stationsDrawer.close() } }
                        }
                        // Mail — green/head, opens compose to this station.
                        Rectangle {
                            width: 54; height: 34; radius: 6
                            color: mailTap.pressed ? "#dbe0e6" : "transparent"
                            border.color: win.drawerHead
                            Text { anchors.centerIn: parent; text: "Mail"; color: win.drawerHead
                                   font.bold: true; font.pixelSize: 13 }
                            TapHandler { id: mailTap; onTapped: {
                                win.composeTo = rosterItem.rosterCall;
                                win.mailOpen = true; stationsDrawer.close() } }
                        }
                    }
                }
            }
            Text {
                visible: station.roster.length === 0
                text: "No stations heard yet."; color: win.drawerSub; font.pixelSize: 13
            }
        }
    }

    // Add a channel: join a room, or open a DM (private channel) with a callsign.
    Popup {
        id: addChan
        anchors.centerIn: Overlay.overlay
        modal: true
        width: Math.min(win.width * 0.85, 340)
        padding: 16
        background: Rectangle { color: "#1a1d22"; radius: 8; border.color: "#444" }
        ColumnLayout {
            width: parent.width
            spacing: 12
            Text { text: "Add channel"; color: win.accent; font.bold: true; font.pixelSize: 16 }
            Field {
                id: addField; Layout.fillWidth: true
                placeholderText: "Room code  or  callsign"
            }
            RowLayout {
                Layout.fillWidth: true
                AccentBtn {
                    Layout.fillWidth: true; text: "Join room"
                    enabled: addField.text.length > 0
                    onClicked: { station.joinRoom(addField.text); addField.text = ""; addChan.close() }
                }
                AccentBtn {
                    Layout.fillWidth: true; text: "New DM"
                    enabled: addField.text.length > 0
                    onClicked: { station.openDm(addField.text); addField.text = ""; addChan.close() }
                }
            }
        }
    }

    // Tap on empty space dismisses the soft keyboard (sits behind the content;
    // interactive controls above consume their own taps).
    MouseArea {
        anchors.fill: parent
        onClicked: { msgField.focus = false; Qt.inputMethod.hide() }
    }

    // ---- Main view: the live stuff ----
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            BurgerBtn { enabled: !win.overlayOpen; onClicked: menu.open() }
            Text {
                text: "Mesh25"; color: win.accent; font.pixelSize: 22; font.bold: true
                Layout.fillWidth: true
            }
            // Beacon-now shortcut — only when we can actually key the radio.
            Item {
                visible: station.connected && station.txAllowed
                Layout.preferredWidth: 44; Layout.preferredHeight: 34
                Rectangle {
                    anchors.fill: parent; radius: 6; border.color: win.accent
                    color: beaconTap.pressed ? "#22262c" : "transparent"
                }
                Canvas {                                   // broadcast glyph: source dot + 2 rings
                    anchors.centerIn: parent; width: 22; height: 22
                    onPaint: {
                        var c = getContext("2d"); c.reset();
                        c.strokeStyle = "#A3E635"; c.fillStyle = "#A3E635"; c.lineWidth = 1.6;
                        c.beginPath(); c.arc(11, 11, 2.4, 0, 2 * Math.PI); c.fill();
                        c.beginPath(); c.arc(11, 11, 6.0, 0, 2 * Math.PI); c.stroke();
                        c.beginPath(); c.arc(11, 11, 9.4, 0, 2 * Math.PI); c.stroke();
                    }
                }
                TapHandler { id: beaconTap; onTapped: station.beaconNow() }
            }
            // Mail shortcut with an in-app unread counter.
            Item {
                Layout.preferredWidth: 44; Layout.preferredHeight: 34
                Rectangle {
                    anchors.fill: parent; radius: 6; border.color: win.accent
                    color: mailTap.pressed ? "#22262c" : "transparent"
                }
                Canvas {                                   // envelope glyph (drawn, always renders)
                    anchors.centerIn: parent; width: 24; height: 17
                    onPaint: {
                        var c = getContext("2d"); c.reset();
                        c.strokeStyle = "#A3E635"; c.lineWidth = 1.6;
                        c.strokeRect(1, 2, 22, 13);
                        c.beginPath(); c.moveTo(1, 2); c.lineTo(12, 10); c.lineTo(23, 2); c.stroke();
                    }
                }
                Rectangle {                                // unread-count bubble
                    visible: station.unreadMail > 0
                    anchors.right: parent.right; anchors.top: parent.top
                    anchors.rightMargin: -2; anchors.topMargin: -2
                    width: Math.max(16, mc.width + 6); height: 16; radius: 8; color: win.accent
                    Text { id: mc; anchors.centerIn: parent; text: station.unreadMail
                           color: "#14161A"; font.bold: true; font.pixelSize: 10 }
                }
                TapHandler { id: mailTap
                    onTapped: { win.composeTo = ""; win.mailOpen = true } }
            }
            // Station count → opens the stations drawer.
            Button {
                enabled: !win.overlayOpen        // don't catch taps falling through an overlay
                text: station.roster.length
                contentItem: Text {
                    text: parent.text; color: win.accent; font.bold: true; font.pixelSize: 15
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    implicitWidth: 44; implicitHeight: 32; radius: 16
                    color: parent.down ? "#22262c" : "transparent"
                    border.color: win.accent; border.width: 1
                }
                onClicked: stationsDrawer.open()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 7
            // Connection status: green dot = on air, red = not.
            Rectangle {
                Layout.alignment: Qt.AlignVCenter
                width: 11; height: 11; radius: 6
                color: station.connected ? win.green : "#ef4444"
            }
            Text {
                Layout.fillWidth: true
                // When connected show the callsign; otherwise the status text
                // (reconnecting / scanning / link closed …).
                text: station.connected ? station.callsign : station.status
                color: station.connected ? "#ffffff" : win.muted
                font.pixelSize: 13; wrapMode: Text.WordWrap
            }
        }

        // Channel strip: CQ / rooms / DMs — the chips scroll sideways when they
        // overflow; the "+" stays pinned on the right, always reachable.
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            ListView {
                id: chanStrip
                Layout.fillWidth: true
                Layout.preferredHeight: 38
                orientation: ListView.Horizontal
                clip: true
                spacing: 6
                model: station.channels
                delegate: Rectangle {
                    required property string modelData
                    property var parts: modelData.split("\u0001")   // key, display, kind, unread
                    property bool isCur: parts[0] === station.currentChannel
                    height: 34
                    width: label.width + 22
                    radius: 6
                    color: isCur ? win.accent : "#1e2228"
                    border.color: isCur ? win.accent : "#444"
                    Row {
                        id: label
                        anchors.centerIn: parent
                        spacing: 5
                        Text {
                            text: parts[1]
                            color: parent.parent.isCur ? "#14161A" : win.txt
                            font.bold: parent.parent.isCur; font.pixelSize: 13
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Rectangle {
                            visible: parseInt(parts[3]) > 0
                            width: 16; height: 16; radius: 8; color: win.green
                            anchors.verticalCenter: parent.verticalCenter
                            Text {
                                anchors.centerIn: parent; text: parts[3]
                                color: "#14161A"; font.bold: true; font.pixelSize: 10
                            }
                        }
                    }
                    MouseArea { anchors.fill: parent; onClicked: station.setCurrentChannel(parts[0]) }
                }
            }
            // Context action on the CURRENT channel: Clear a room's messages (trash
            // icon) or Close a DM (X). Compact, same footprint as "+".
            Rectangle {
                Layout.preferredWidth: 40; Layout.preferredHeight: 34; radius: 6
                property bool isDm: station.currentKind === "dm"
                property color tint: isDm ? "#ef4444" : win.muted
                color: ctxTap.pressed ? "#22262c" : "transparent"
                border.color: tint
                // Close: an X
                Text {
                    visible: parent.isDm; anchors.centerIn: parent; text: "X"
                    color: parent.tint; font.bold: true; font.pixelSize: 16
                }
                // Clear: a little trash can (lid + handle + body)
                Item {
                    visible: !parent.isDm; anchors.centerIn: parent; width: 16; height: 16
                    Rectangle { width: 6; height: 2; radius: 1; color: parent.parent.tint
                                anchors.horizontalCenter: parent.horizontalCenter; y: 1 }   // handle
                    Rectangle { width: 16; height: 2; radius: 1; color: parent.parent.tint; y: 4 } // lid
                    Rectangle { width: 11; height: 9; radius: 2; color: "transparent"
                                border.color: parent.parent.tint; border.width: 1.5
                                anchors.horizontalCenter: parent.horizontalCenter; y: 7 }   // body
                }
                TapHandler {
                    id: ctxTap
                    onTapped: {
                        if (parent.isDm) station.closeChannel(station.currentChannel);
                        else             station.clearChannel(station.currentChannel);
                    }
                }
            }
            // Pinned "+" — add a room or a DM; always visible regardless of overflow.
            Button {
                Layout.preferredWidth: 40; Layout.preferredHeight: 34
                contentItem: Text {
                    text: "+"; color: win.accent; font.bold: true; font.pixelSize: 20
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle { radius: 6; color: parent.down ? "#22262c" : "transparent"; border.color: win.accent }
                onClicked: addChan.open()
            }
        }

        // Keep the active channel's chip in view when switching.
        Connections {
            target: station
            function onCurrentChannelChanged() {
                var cs = station.channels;
                for (var i = 0; i < cs.length; i++)
                    if (cs[i].split("\u0001")[0] === station.currentChannel) {
                        chanStrip.positionViewAtIndex(i, ListView.Contain);
                        break;
                    }
            }
        }

        Rectangle {
            Layout.fillWidth: true; Layout.fillHeight: true
            color: "#0f1114"; border.color: "#333"
            ListView {
                id: traffic
                anchors.fill: parent; anchors.margins: 8; clip: true
                spacing: 7
                model: station.lines
                onCountChanged: positionViewAtEnd()
                // Desktop-style line: "sender  time · #n · ✓" then the text.
                delegate: Column {
                    required property string modelData
                    property var p: modelData.split("\u0001")   // who, meta, text, flags
                    property bool mine: p[3] === "m"
                    property bool sys: p[3] === "s"
                    width: ListView.view.width
                    spacing: 1

                    Text {                                       // system line
                        visible: parent.sys
                        width: parent.width; wrapMode: Text.WrapAnywhere
                        text: parent.p[2]; color: win.muted
                        font.italic: true; font.pixelSize: 12
                    }
                    Row {                                        // sender + meta
                        visible: !parent.sys
                        spacing: 6
                        Text {
                            text: parent.parent.p[0]
                            color: parent.parent.mine ? win.accent : win.call
                            font.bold: true; font.pixelSize: 14
                        }
                        Text {
                            text: parent.parent.p[1]
                            color: win.muted; font.pixelSize: 11
                        }
                    }
                    Text {                                       // message text
                        visible: !parent.sys
                        width: parent.width; wrapMode: Text.WrapAnywhere
                        text: parent.p[2]; color: win.txt; font.pixelSize: 14
                    }
                }
            }
        }

        // Just the message field — send with the keyboard's Send key; dismiss
        // with Android's keyboard-down button. (No on-screen Send/Clear.)
        Field {
            id: msgField
            Layout.fillWidth: true
            enabled: station.connected && station.txAllowed
            placeholderText: !station.txAllowed ? "Set your callsign to transmit"
                             : "Message to " + station.currentChannel
            EnterKey.type: Qt.EnterKeySend
            onAccepted: { if (text.length) { station.sendText(text); text = "" } }
        }
    }

    // Full-screen map overlay (loaded on demand so tiles/network stay idle
    // until opened).
    Loader {
        anchors.fill: parent
        active: win.mapOpen
        sourceComponent: Component {
            MapView {
                sta: station        // the Station object (property renamed to avoid self-shadow)
                // Defer the unload: closing during the tap's release would let
                // that release fall through to the UI beneath (opening a drawer).
                onClosed: Qt.callLater(function(){ win.mapOpen = false })
            }
        }
    }

    // Full-screen Keys overlay.
    Loader {
        anchors.fill: parent
        active: win.keysOpen
        sourceComponent: Component {
            KeysView {
                sta: station
                onClosed: Qt.callLater(function(){ win.keysOpen = false })
            }
        }
    }

    // Full-screen Mail overlay.
    Loader {
        anchors.fill: parent
        active: win.mailOpen
        onActiveChanged: if (station) station.setMailOpen(active)   // mute mail alerts while open
        sourceComponent: Component {
            MailView {
                sta: station
                prefillTo: win.composeTo
                onClosed: Qt.callLater(function(){ win.mailOpen = false })
            }
        }
    }

    // ---- transient toast (bottom-center), for manual actions like Beacon-now ----
    Rectangle {
        id: toast
        z: 10000
        property string message: ""
        opacity: 0
        visible: opacity > 0
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 56
        radius: 8
        color: "#1e2228"
        border.color: win.accent
        width: toastText.implicitWidth + 32
        height: toastText.implicitHeight + 20
        Text {
            id: toastText
            anchors.centerIn: parent
            text: toast.message
            color: win.txt; font.pixelSize: 14
        }
        Behavior on opacity { NumberAnimation { duration: 180 } }
        Timer { id: toastTimer; interval: 2200; onTriggered: toast.opacity = 0 }
        function show(msg) { message = msg; opacity = 1.0; toastTimer.restart() }
        Connections {
            target: station
            function onToast(text) { toast.show(text) }
        }
    }
}
