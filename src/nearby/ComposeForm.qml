import QtQuick
import Zirah.Ui
import Zirah.Nearby
import "Glyphs.js" as G

// Text or a link to send: pick devices, type or paste, Send. A link arrives as
// a link to tap; nothing opens by itself on either side. Shown in the window's
// sheet (ComposeSheet) or in a small window of its own (ComposeWindow).
Column {
    id: sheet
    spacing: 12
    signal dismissed()
    property var chosen: []
    property bool touched: false         // the person picked or unpicked a device
    readonly property string link: Nearby.linkIn(area.text)
    // The page's title when a link came from Firefox: shown here, not sent (a
    // message that is only the address is a link the phone can open)
    property string linkTitle: ""
    property string titledLink: ""
    readonly property bool titled: linkTitle !== "" && link === titledLink
    // Send: a device chosen and something typed (the small window's File › Send asks this too)
    readonly property bool canSend: chosen.length > 0 && area.text.trim() !== ""
    function send() {
        if (!canSend) return
        for (const id of chosen) Nearby.send(id, area.text)
        dismissed()
    }
    function reset(text, title) {
        area.text = text || ""
        linkTitle = title || ""
        titledLink = Nearby.linkIn(area.text)
        chosen = Nearby.peers.length === 1 ? [Nearby.peers[0].id] : []
        touched = false
        area.forceActiveFocus()
        area.cursorPosition = area.text.length
    }
    // The only device nearby is picked for you, also when it shows up after the sheet opened
    Connections {
        target: Nearby
        function onChanged() {
            if (!sheet.touched && sheet.chosen.length === 0 && Nearby.peers.length === 1) sheet.chosen = [Nearby.peers[0].id]
        }
    }
    function toggle(id) {
        touched = true
        const i = chosen.indexOf(id)
        const copy = chosen.slice()
        if (i >= 0) copy.splice(i, 1); else copy.push(id)
        chosen = copy
    }

    Flow {
        width: parent.width
        spacing: 8
        Text { height: 28; verticalAlignment: Text.AlignVCenter; text: qsTr("To"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        Repeater {
            model: Nearby.peers
            delegate: Rectangle {
                required property var modelData
                readonly property bool on: sheet.chosen.indexOf(modelData.id) >= 0
                height: 28; width: chipText.implicitWidth + 40
                radius: Theme.c.square ? 0 : 14
                color: on ? win.soft("accent") : "transparent"
                border.width: on ? 2 : 1
                border.color: on ? win.fill("accent") : Theme.c.cardBorder
                Rectangle {
                    x: 5; anchors.verticalCenter: parent.verticalCenter
                    width: 18; height: 18; radius: Theme.c.square ? 0 : 9
                    color: parent.on ? win.fill("accent") : Qt.alpha(Theme.c.text, 0.08)
                    PathIcon { anchors.centerIn: parent; size: 11; lineWidth: 2.4; path: G.device(modelData.type, modelData.kind); color: parent.parent.on ? "#FFFFFF" : Theme.c.text }
                }
                Text { id: chipText; x: 29; anchors.verticalCenter: parent.verticalCenter; text: win.deviceName(modelData)
                       color: parent.on ? win.tone("accent") : Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                MouseArea { anchors.fill: parent; onClicked: sheet.toggle(modelData.id) }
            }
        }
        Text {
            visible: Nearby.peers.length === 0
            height: 28; verticalAlignment: Text.AlignVCenter
            text: qsTr("No devices nearby yet: open LocalSend on the phone.")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }
    Rectangle {
        width: parent.width; height: 150
        radius: Theme.c.fieldRadius
        color: Theme.c.fieldBg
        border.width: 1; border.color: area.activeFocus ? win.fill("accent") : Theme.c.fieldBorder
        Flickable {
            id: flick
            anchors.fill: parent; anchors.margins: 12
            contentHeight: area.implicitHeight
            clip: true
            TextEdit {
                id: area
                width: flick.width
                wrapMode: TextEdit.Wrap
                color: Theme.c.fieldText; selectionColor: win.fill("accent"); selectedTextColor: "#FFFFFF"
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
                Text { visible: area.text === ""; text: qsTr("Type or paste a message or a link"); color: Theme.c.muted; font: area.font }
                SpellCheck { field: "nearby/message"; place: qsTr("Nearby Share’s messages"); app: "Nearby Share" }
            }
        }
    }
    Rectangle {
        visible: sheet.link !== ""
        width: parent.width; height: sheet.titled ? 68 : 52
        radius: Theme.c.itemRadius
        color: Theme.c.card; border.width: 1; border.color: Theme.c.cardBorder
        PathIcon { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 20; path: G.link; color: win.tone("accent") }
        Column {
            x: 44; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 60
            Text { width: parent.width; elide: Text.ElideRight; visible: sheet.titled; text: sheet.linkTitle; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideMiddle; text: sheet.titled ? sheet.link : qsTr("A link: %1").arg(sheet.link)
                   color: sheet.titled ? Theme.c.muted : Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(sheet.titled ? 11.5 : 12.5); font.weight: sheet.titled ? Font.Normal : Font.DemiBold }
            Text { text: qsTr("It arrives as a link to tap. Nothing opens by itself on either side."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
        }
    }
    Item {
        width: parent.width; height: 34
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - buttons.width - 12; wrapMode: Text.Wrap
            text: qsTr("Text goes the same encrypted way as files. Long text goes as a .txt file.")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Row {
            id: buttons
            anchors.right: parent.right
            spacing: 8
            FButton {
                id: cancelButton
                text: qsTr("Cancel"); onClicked: sheet.dismissed()
                HoverHandler { id: cancelButtonHover }
                HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; text: qsTr("Cancel") + " (Esc)" }
            }
            FButton {
                text: sheet.chosen.length > 1 ? win.plural(sheet.chosen.length, qsTr("Send to %1 device"), qsTr("Send to %1 devices")) : qsTr("Send")
                primary: true
                enabled: sheet.canSend
                onClicked: sheet.send()
            }
        }
    }
}
