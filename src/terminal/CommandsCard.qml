import QtQuick
import Zirah.Ui
import Zirah.Terminal

// Terminal's Commands, a card under its button: the commands the person
// saved and the computers in ~/.ssh/config. Choosing one types it at the
// prompt and nothing more: it runs only when the person presses Enter.
// Up and Down move, Enter chooses, Delete forgets a saved command.
Glass {
    id: card
    kind: "menu"
    signal typeCommand(string command)
    signal saveRequested()
    signal closeRequested()
    readonly property var t: Theme.t
    readonly property bool square: t.appRadius === 0
    property var rows: []
    property int current: -1
    width: 380
    height: Math.min(list.contentHeight + 12, 460)

    function refresh() {
        const out = [{ kind: "head", label: qsTr("Saved commands") }]
        const saved = TerminalApp.commands
        if (saved.length === 0) out.push({ kind: "note", label: qsTr("None yet. Save one you type often.") })
        saved.forEach((c, i) => out.push({ kind: "saved", index: i, label: c.name, command: c.command }))
        const hosts = TerminalApp.sshHosts()
        if (hosts.length) {
            out.push({ kind: "head", label: qsTr("Connect to (from ~/.ssh/config)") })
            hosts.forEach(h => out.push({ kind: "host", label: h.name, command: "ssh " + h.name, detail: h.detail }))
        }
        out.push({ kind: "save", label: qsTr("Save a command…") })
        rows = out
        if (current >= rows.length || (current >= 0 && !usable(current))) current = -1
    }
    function usable(i) { return i >= 0 && i < rows.length && (rows[i].kind === "saved" || rows[i].kind === "host" || rows[i].kind === "save") }
    function step(dir) {
        let i = current
        for (let n = 0; n < rows.length; ++n) {
            i = (i + dir + rows.length) % rows.length
            if (usable(i)) { current = i; list.positionViewAtIndex(i, ListView.Contain); return }
        }
    }
    function choose(i) {
        const r = rows[i]
        if (!r) return
        if (r.kind === "save") saveRequested()
        else if (r.kind === "saved" || r.kind === "host") typeCommand(r.command)
    }
    Component.onCompleted: refresh()
    Connections { target: TerminalApp; function onCommandsChanged() { card.refresh() } }

    Keys.onEscapePressed: closeRequested()
    Keys.onUpPressed: step(-1)
    Keys.onDownPressed: step(1)
    Keys.onReturnPressed: if (current >= 0) choose(current)
    Keys.onEnterPressed: if (current >= 0) choose(current)
    Keys.onDeletePressed: if (current >= 0 && rows[current].kind === "saved") TerminalApp.removeCommand(rows[current].index)
    Accessible.role: Accessible.List
    Accessible.name: qsTr("Commands")

    ListView {
        id: list
        anchors.fill: parent
        anchors.margins: 6
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: card.rows
        delegate: Item {
            id: row
            required property var modelData
            required property int index
            readonly property bool head: modelData.kind === "head"
            readonly property bool lit: index === card.current
            width: ListView.view.width
            height: head ? (index === 0 ? 26 : 34) : modelData.kind === "note" ? 28 : (modelData.command ? 46 : 34)

            Rectangle {
                anchors.fill: parent
                visible: !row.head && row.modelData.kind !== "note"
                radius: card.square ? 0 : 6
                color: row.lit ? card.t.hover : "transparent"
            }
            Text {
                visible: row.head
                x: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 5
                text: row.modelData.label
                color: card.t.muted
                font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
            Text {
                visible: row.modelData.kind === "note"
                x: 10; anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.label
                color: card.t.muted
                font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Column {
                visible: !row.head && row.modelData.kind !== "note"
                x: 10; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 20 - (forget.visible ? forget.width + 4 : 0)
                spacing: 2
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: row.modelData.label
                    color: row.modelData.kind === "save" ? card.t.accent : card.t.text
                    font.family: card.t.font; font.pixelSize: Theme.fs(13)
                    font.weight: row.modelData.kind === "save" ? Font.DemiBold : Font.Normal
                }
                Text {
                    visible: !!row.modelData.command
                    width: parent.width
                    elide: Text.ElideRight
                    text: row.modelData.command || ""
                    color: card.t.muted
                    font.family: card.t.monoFont; font.pixelSize: Theme.fs(12)
                }
            }
            MouseArea {
                anchors.fill: parent
                enabled: card.usable(row.index)
                hoverEnabled: true
                onEntered: card.current = row.index
                onClicked: card.choose(row.index)
            }
            // Forget a saved command
            Rectangle {
                id: forget
                visible: row.modelData.kind === "saved" && row.lit
                anchors.right: parent.right; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: 22; height: 22
                radius: card.square ? 0 : 11
                color: forgetMouse.containsMouse ? Qt.rgba(0.5, 0.5, 0.5, 0.25) : "transparent"
                PathIcon { anchors.centerIn: parent; size: 10; lineWidth: 3; path: "M6 6L18 18 M18 6L6 18"; color: card.t.muted }
                MouseArea { id: forgetMouse; anchors.fill: parent; hoverEnabled: true; onClicked: TerminalApp.removeCommand(row.modelData.index) }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Forget “%1”").arg(row.modelData.label)
            }
            Accessible.role: row.head ? Accessible.StaticText : Accessible.ListItem
            Accessible.name: row.modelData.label + (row.modelData.command ? ": " + row.modelData.command : "")
        }
    }
}
