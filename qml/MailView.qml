// Mesh25 Android — Email (mail + parking store-and-forward). Inbox / Sent,
// compose, read, and "check parked mail". Author: Sylvain Deguire (VA2OPS).
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic

Item {
    id: mail
    property var sta
    property string prefillTo: ""     // open straight into compose to this call
    signal closed()

    property string mode: "list"      // list | read | compose
    property string tab:  "inbox"     // inbox | sent
    property var    cur: null        // the mail being read

    Component.onCompleted: if (prefillTo.length) startCompose(prefillTo, "")
    // Prefill + switch to compose. Set the fields directly so they stay editable.
    function startCompose(to, subj) {
        toF.text = to; subjF.text = subj; bodyF.text = "";
        cur = null; mode = "compose";
    }

    readonly property color bg:     "#14161A"
    readonly property color card:   "#1e2228"
    readonly property color accent: "#A3E635"
    readonly property color call:   "#5CC8E8"
    readonly property color muted:  "#9aa0a8"
    readonly property color txt:    "#e8e8e8"
    readonly property color green:  "#4ade80"

    function fmtTime(ts) {
        if (!ts) return "";
        return new Date(ts * 1000).toLocaleString(Qt.locale(), "MMM d  hh:mm");
    }

    Rectangle { anchors.fill: parent; color: mail.bg }

    // dark text field
    component F: TextField {
        color: mail.txt; placeholderTextColor: mail.muted; selectByMouse: true
        background: Rectangle { color: "#1e2228"; radius: 3
            border.color: parent.activeFocus ? mail.accent : "#555" }
    }
    component Btn: Rectangle {
        property alias label: t.text; property bool flat: false
        signal clicked()
        implicitWidth: t.width + 28; height: 40; radius: 6
        color: flat ? "transparent" : (ta.pressed ? "#8fcc2e" : mail.accent)
        border.color: flat ? mail.muted : "transparent"
        Text { id: t; anchors.centerIn: parent; color: flat ? mail.txt : "#14161A"
               font.bold: true; font.pixelSize: 14 }
        TapHandler { id: ta; onTapped: parent.clicked() }
    }

    ColumnLayout {
        anchors.fill: parent; anchors.margins: 12; spacing: 10

        // ---- header ----
        RowLayout {
            Layout.fillWidth: true
            Text { text: mail.mode === "compose" ? "New message"
                        : mail.mode === "read" ? "Message" : "Email"
                   color: mail.accent; font.pixelSize: 22; font.bold: true; Layout.fillWidth: true }
            Rectangle {
                width: 46; height: 40; radius: 8; border.color: mail.accent
                color: xta.pressed ? "#22262c" : "transparent"
                Text { anchors.centerIn: parent; text: "X"; color: mail.accent
                       font.bold: true; font.pixelSize: 18 }
                TapHandler { id: xta; onTapped: {
                    if (mail.mode === "list") mail.closed(); else mail.mode = "list" } }
            }
        }

        // ================= LIST =================
        ColumnLayout {
            visible: mail.mode === "list"
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 10

            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Repeater {
                    model: [ { k: "inbox", n: "Inbox" }, { k: "sent", n: "Sent" },
                             { k: "parking", n: "Parking" } ]
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true; height: 40; radius: 6
                        property bool on: mail.tab === modelData.k
                        color: on ? "#2a2f36" : "transparent"
                        border.color: on ? mail.accent : "#3a3f45"
                        Text { anchors.centerIn: parent
                               text: modelData.n + (modelData.k === "inbox" && mail.sta
                                     && mail.sta.unreadMail > 0 ? "  (" + mail.sta.unreadMail + ")" : "")
                               color: on ? mail.accent : mail.muted; font.bold: true; font.pixelSize: 14 }
                        TapHandler { onTapped: {
                            mail.tab = modelData.k;
                            if (modelData.k === "parking" && mail.sta) mail.sta.refreshHeld();
                        } }
                    }
                }
            }
            RowLayout {
                visible: mail.tab !== "parking"
                Layout.fillWidth: true; spacing: 8
                Btn { label: "Compose"; onClicked: mail.startCompose("", "") }
                Btn { label: "Check parked"; flat: true
                      onClicked: if (mail.sta) mail.sta.requestParkedMail() }
                Item { Layout.fillWidth: true }
            }

            ListView {
                visible: mail.tab !== "parking"
                Layout.fillWidth: true; Layout.fillHeight: true; clip: true; spacing: 6
                model: mail.sta ? (mail.tab === "sent" ? mail.sta.sent : mail.sta.inbox) : []
                delegate: Item {
                    id: row
                    required property var modelData
                    width: ListView.view.width
                    implicitHeight: card.implicitHeight
                    function removeSelf() {
                        if (!mail.sta) return;
                        if (mail.tab === "sent") mail.sta.deleteSent(modelData.id);
                        else                     mail.sta.deleteInbox(modelData.id);
                    }
                    // Red "Delete" revealed as the card slides left (stays put).
                    Rectangle {
                        anchors.fill: parent; radius: 6; color: "#ef4444"
                        Text { anchors.right: parent.right; anchors.rightMargin: 16
                               anchors.verticalCenter: parent.verticalCenter
                               text: "Delete"; color: "#ffffff"; font.bold: true; font.pixelSize: 14 }
                    }
                    Rectangle {
                        id: card
                        width: parent.width
                        implicitHeight: col.implicitHeight + 16
                        radius: 6; color: mail.card; border.color: "#333"
                        Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                        Column {
                            id: col
                            anchors.left: parent.left; anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter; anchors.margins: 10
                            spacing: 3
                            Row {
                                spacing: 8; width: parent.width
                                Rectangle {                       // unread dot (inbox)
                                    visible: mail.tab === "inbox" && !modelData.read
                                    width: 9; height: 9; radius: 5; color: mail.accent
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    text: (mail.tab === "inbox" ? modelData.from : modelData.to)
                                    color: mail.call; font.bold: true; font.pixelSize: 15
                                }
                                Item { width: 4 }
                                Text {   // sent: ack state
                                    visible: mail.tab === "sent"
                                    text: modelData.ack ? "✓" : "⏳"
                                    color: modelData.ack ? mail.green : mail.muted; font.pixelSize: 13
                                }
                            }
                            Text { width: parent.width; elide: Text.ElideRight
                                   text: modelData.subject && modelData.subject.length ? modelData.subject
                                         : "(no subject)"
                                   color: mail.txt
                                   font.bold: mail.tab === "inbox" && !modelData.read
                                   font.pixelSize: 14 }
                            Text { text: mail.fmtTime(modelData.ts)
                                   + (modelData.parked ? "  ·  parked" : "")
                                   + (modelData.mesh ? "  ·  mesh" : "")
                                   color: mail.muted; font.pixelSize: 11 }
                        }
                        // Swipe left to delete; tap (when not swiped) to open.
                        DragHandler {
                            yAxis.enabled: false
                            xAxis.enabled: true; xAxis.minimum: -card.width; xAxis.maximum: 0
                            target: card
                            onActiveChanged: if (!active) {
                                if (card.x < -card.width * 0.4) row.removeSelf();
                                else card.x = 0;
                            }
                        }
                        TapHandler { onTapped: {
                            if (card.x < -4) { card.x = 0; return; }   // was mid-swipe
                            mail.cur = modelData; mail.mode = "read";
                            if (mail.tab === "inbox" && mail.sta) mail.sta.markMailRead(modelData.id);
                        } }
                    }
                }
            }
            Text { visible: mail.tab !== "parking" && mail.sta
                            && (mail.tab === "sent" ? mail.sta.sent.length : mail.sta.inbox.length) === 0
                   text: mail.tab === "sent" ? "Nothing sent yet."
                                             : "No mail. Tap “Check parked” to pull any held for you."
                   color: mail.muted; font.pixelSize: 13; Layout.fillWidth: true; wrapMode: Text.WordWrap }

            // -------- Parking (mailbox host): hold mail for offline stations --------
            ColumnLayout {
                visible: mail.tab === "parking"
                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "Act as a mailbox"; color: mail.txt; font.pixelSize: 15
                           Layout.fillWidth: true }
                    Rectangle {                       // on/off toggle
                        width: 46; height: 26; radius: 13
                        color: (mail.sta && mail.sta.parkingHost) ? mail.accent : "#3a3f45"
                        Rectangle {
                            width: 20; height: 20; radius: 10; color: "#ffffff"
                            anchors.verticalCenter: parent.verticalCenter
                            x: (mail.sta && mail.sta.parkingHost) ? parent.width - width - 3 : 3
                            Behavior on x { NumberAnimation { duration: 120 } }
                        }
                        TapHandler { onTapped: if (mail.sta) mail.sta.parkingHost = !mail.sta.parkingHost }
                    }
                }
                Text {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: "When on, this station holds mail addressed to stations that are "
                        + "offline and delivers it automatically when it next hears them."
                    color: mail.muted; font.pixelSize: 12
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: "#333" }
                Text { text: "Holding (" + (mail.sta ? mail.sta.heldMail.length : 0) + ")"
                       color: mail.muted; font.pixelSize: 12 }

                ListView {
                    Layout.fillWidth: true; Layout.fillHeight: true; clip: true; spacing: 6
                    model: mail.sta ? mail.sta.heldMail : []
                    delegate: Rectangle {
                        required property var modelData
                        width: ListView.view.width
                        implicitHeight: hc.implicitHeight + 16
                        radius: 6; color: mail.card; border.color: "#333"
                        Column {
                            id: hc
                            anchors.left: parent.left; anchors.right: actions.left
                            anchors.verticalCenter: parent.verticalCenter; anchors.margins: 10
                            spacing: 2
                            Text { text: (modelData.from || "?") + "  →  " + (modelData.to || "?")
                                   color: mail.call; font.bold: true; font.pixelSize: 14 }
                            Text { width: parent.width; elide: Text.ElideRight
                                   text: modelData.subject && modelData.subject.length
                                         ? modelData.subject : "(no subject)"
                                   color: mail.txt; font.pixelSize: 13 }
                        }
                        Row {
                            id: actions
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            anchors.rightMargin: 8; spacing: 6
                            Rectangle {
                                width: 54; height: 34; radius: 6; color: "transparent"; border.color: mail.accent
                                Text { anchors.centerIn: parent; text: "Send"; color: mail.accent
                                       font.bold: true; font.pixelSize: 12 }
                                TapHandler { onTapped: if (mail.sta) mail.sta.parkSend(modelData.id) }
                            }
                            Rectangle {
                                width: 54; height: 34; radius: 6; color: "transparent"; border.color: "#ef4444"
                                Text { anchors.centerIn: parent; text: "Drop"; color: "#ef4444"
                                       font.bold: true; font.pixelSize: 12 }
                                TapHandler { onTapped: if (mail.sta) mail.sta.parkRemove(modelData.id) }
                            }
                        }
                    }
                }
                Text { visible: mail.sta && mail.sta.heldMail.length === 0
                       text: mail.sta && mail.sta.parkingHost ? "Nothing held right now."
                                                              : "Mailbox is off."
                       color: mail.muted; font.pixelSize: 13; Layout.fillWidth: true }
            }
        }

        // ================= READ =================
        ColumnLayout {
            visible: mail.mode === "read" && mail.cur !== null
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 8
            Text { text: (mail.cur ? (mail.tab === "inbox" ? "From " + mail.cur.from
                                                            : "To " + mail.cur.to) : "")
                   color: mail.call; font.bold: true; font.pixelSize: 16 }
            Text { text: mail.cur ? (mail.cur.subject && mail.cur.subject.length
                                      ? mail.cur.subject : "(no subject)") : ""
                   color: mail.txt; font.bold: true; font.pixelSize: 18; Layout.fillWidth: true
                   wrapMode: Text.WrapAnywhere }
            Text { text: mail.cur ? mail.fmtTime(mail.cur.ts) : ""; color: mail.muted; font.pixelSize: 12 }
            Rectangle { Layout.fillWidth: true; height: 1; color: "#333" }
            Flickable {
                Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                contentHeight: bodyT.height
                Text { id: bodyT; width: parent.width; wrapMode: Text.WrapAnywhere
                       text: mail.cur ? mail.cur.body : ""; color: mail.txt; font.pixelSize: 15 }
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Btn { visible: mail.tab === "inbox"; label: "Reply"
                      onClicked: mail.startCompose(mail.cur ? mail.cur.from : "",
                                 (mail.cur && mail.cur.subject) ? "Re: " + mail.cur.subject : "") }
                Item { Layout.fillWidth: true }
                Btn { label: "Delete"; flat: true
                      onClicked: {
                          if (!mail.sta || !mail.cur) return;
                          if (mail.tab === "inbox") mail.sta.deleteInbox(mail.cur.id);
                          else                      mail.sta.deleteSent(mail.cur.id);
                          mail.mode = "list";
                      } }
            }
        }

        // ================= COMPOSE =================
        ColumnLayout {
            visible: mail.mode === "compose"
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 8
            F { id: toF; Layout.fillWidth: true; placeholderText: "To  (callsign, e.g. VA2GWM)" }
            F { id: subjF; Layout.fillWidth: true; placeholderText: "Subject" }
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 3
                color: "#1e2228"; border.color: bodyF.activeFocus ? mail.accent : "#555"
                Flickable {
                    anchors.fill: parent; anchors.margins: 6; clip: true
                    TextArea.flickable: TextArea {
                        id: bodyF; color: mail.txt; wrapMode: TextEdit.Wrap
                        placeholderText: "Message (max 500 chars)"; placeholderTextColor: mail.muted
                        selectByMouse: true; background: null
                    }
                    ScrollBar.vertical: ScrollBar {}
                }
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 10
                Rectangle {                           // mesh toggle
                    width: 22; height: 22; radius: 4; color: meshOn ? mail.accent : "transparent"
                    border.color: mail.muted
                    property bool meshOn: false; id: meshBox
                    Text { anchors.centerIn: parent; visible: meshBox.meshOn; text: "✓"
                           color: "#14161A"; font.bold: true }
                    TapHandler { onTapped: meshBox.meshOn = !meshBox.meshOn }
                }
                Text { text: "Send via mesh (relay)"; color: mail.muted; font.pixelSize: 13 }
                Item { Layout.fillWidth: true }
                Btn { label: "Park"; flat: true       // hold until the recipient is heard
                      onClicked: {
                          if (!mail.sta || toF.text.trim().length === 0) return;
                          mail.sta.parkMail(toF.text, subjF.text, bodyF.text);
                          mail.tab = "sent"; mail.mode = "list";
                      } }
                Btn { label: "Send"
                      onClicked: {
                          if (!mail.sta || toF.text.trim().length === 0) return;
                          mail.sta.sendMail(toF.text, subjF.text, bodyF.text, meshBox.meshOn);
                          mail.tab = "sent"; mail.mode = "list";
                      } }
            }
        }
    }
}
