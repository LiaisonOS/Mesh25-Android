// Mesh25 Android — Key management. The engine does all the crypto; this screen
// shows our own fingerprint, the known signing keys and their trust state, warns
// on a changed key, and drives verify/request/forget. Author: VA2OPS.
import QtQuick
import QtQuick.Layouts

Item {
    id: keys
    property var sta
    signal closed()

    readonly property color bg:     "#14161A"
    readonly property color card:   "#1e2228"
    readonly property color accent: "#A3E635"
    readonly property color call:   "#5CC8E8"
    readonly property color muted:  "#9aa0a8"
    readonly property color txt:    "#e8e8e8"
    readonly property color warn:   "#f59e0b"
    readonly property color bad:    "#ef4444"

    Rectangle { anchors.fill: parent; color: keys.bg }
    Component.onCompleted: if (sta) sta.refreshKeys()

    ColumnLayout {
        anchors.fill: parent; anchors.margins: 12; spacing: 10

        // ---- header ----
        RowLayout {
            Layout.fillWidth: true
            Text { text: "Keys"; color: keys.accent; font.pixelSize: 22
                   font.bold: true; Layout.fillWidth: true }
            Rectangle {
                width: 46; height: 40; radius: 8; border.color: keys.accent
                color: closeTap.pressed ? "#22262c" : "transparent"
                Text { anchors.centerIn: parent; text: "X"; color: keys.accent
                       font.bold: true; font.pixelSize: 18 }
                TapHandler { id: closeTap; onTapped: keys.closed() }
            }
        }

        // ---- key-changed alert ----
        Rectangle {
            visible: sta && sta.keyChangedCall !== ""
            Layout.fillWidth: true; radius: 8; color: "#3a1d1d"; border.color: keys.bad
            implicitHeight: ban.implicitHeight + 20
            ColumnLayout {
                id: ban
                anchors.left: parent.left; anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter; anchors.margins: 10
                spacing: 6
                Text { text: "KEY CHANGED"; color: keys.bad; font.bold: true; font.pixelSize: 15 }
                Text {
                    Layout.fillWidth: true; wrapMode: Text.WrapAnywhere
                    color: keys.txt; font.pixelSize: 13
                    text: (sta ? sta.keyChangedCall : "") + " is signing with a NEW key.\n"
                          + "Accept only if you know it re-keyed. New fp:\n"
                          + (sta ? sta.keyChangedFp : "")
                }
                RowLayout {
                    spacing: 8
                    Rectangle {
                        width: 120; height: 38; radius: 6; color: keys.accent
                        Text { anchors.centerIn: parent; text: "Accept new"
                               color: "#14161A"; font.bold: true; font.pixelSize: 14 }
                        TapHandler { onTapped: if (sta) sta.keyAcceptChange() }
                    }
                    Rectangle {
                        width: 100; height: 38; radius: 6; color: "transparent"; border.color: keys.muted
                        Text { anchors.centerIn: parent; text: "Dismiss"; color: keys.txt; font.pixelSize: 14 }
                        TapHandler { onTapped: if (sta) sta.keyDismissChange() }
                    }
                }
            }
        }

        // ---- my identity ----
        Rectangle {
            Layout.fillWidth: true; radius: 8; color: keys.card; border.color: "#333"
            implicitHeight: me.implicitHeight + 20
            ColumnLayout {
                id: me
                anchors.left: parent.left; anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter; anchors.margins: 10
                spacing: 3
                Text { text: "My identity"; color: keys.muted; font.pixelSize: 12 }
                Text { text: sta ? sta.callsign : ""; color: keys.call
                       font.bold: true; font.pixelSize: 18 }
                Text { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere
                       color: keys.txt; font.pixelSize: 12
                       text: "fp: " + (sta ? sta.myFingerprint : "") }
                Text { text: sta && sta.signing ? "signing ON" : "NOT signing (no private key)"
                       color: sta && sta.signing ? keys.accent : keys.warn; font.pixelSize: 12 }
            }
        }

        // ---- request all ----
        Rectangle {
            Layout.fillWidth: true; height: 42; radius: 6
            color: reqTap.pressed ? "#8fcc2e" : keys.accent
            Text { anchors.centerIn: parent; text: "Request all keys"
                   color: "#14161A"; font.bold: true; font.pixelSize: 14 }
            TapHandler { id: reqTap; onTapped: if (sta) sta.keyRequestAll() }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: "#333" }
        Text { text: "Known stations (" + (sta ? sta.keys.length : 0) + ")"
               color: keys.muted; font.pixelSize: 12 }

        // ---- the key list ----
        ListView {
            Layout.fillWidth: true; Layout.fillHeight: true; clip: true; spacing: 6
            model: sta ? sta.keys : []
            delegate: Rectangle {
                required property var modelData
                width: ListView.view.width
                implicitHeight: row.implicitHeight + 16
                radius: 6; color: keys.card; border.color: "#333"
                ColumnLayout {
                    id: row
                    anchors.left: parent.left; anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter; anchors.margins: 10
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        Text { text: modelData.call; color: keys.call
                               font.bold: true; font.pixelSize: 15 }
                        Text {
                            text: modelData.me ? "ME"
                                  : (modelData.verified ? "✓ verified" : "seen")
                            color: modelData.me ? keys.muted
                                   : (modelData.verified ? keys.accent : keys.warn)
                            font.pixelSize: 11
                        }
                        Item { Layout.fillWidth: true }
                    }
                    Text { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere
                           color: keys.muted; font.pixelSize: 11
                           text: "fp: " + modelData.fingerprint }
                    RowLayout {
                        visible: !modelData.me; spacing: 8
                        Rectangle {
                            visible: !modelData.verified
                            width: 82; height: 34; radius: 6; color: keys.accent
                            Text { anchors.centerIn: parent; text: "Verify"
                                   color: "#14161A"; font.bold: true; font.pixelSize: 13 }
                            TapHandler { onTapped: if (sta) sta.keyVerify(modelData.call) }
                        }
                        Rectangle {
                            width: 82; height: 34; radius: 6; color: "transparent"; border.color: keys.muted
                            Text { anchors.centerIn: parent; text: "Request"; color: keys.txt; font.pixelSize: 13 }
                            TapHandler { onTapped: if (sta) sta.keyRequest(modelData.call) }
                        }
                        Rectangle {
                            width: 82; height: 34; radius: 6; color: "transparent"; border.color: keys.bad
                            Text { anchors.centerIn: parent; text: "Forget"; color: keys.bad; font.pixelSize: 13 }
                            TapHandler { onTapped: if (sta) sta.keyForget(modelData.call) }
                        }
                    }
                }
            }
        }
    }
}
