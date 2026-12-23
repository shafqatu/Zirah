import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// One answer to a question a workflow asks: from the Gallery ("Where do your
// scans land?") or from one that came from someone else ("Which folder is
// the project?", theirs shown and not used). By its type: a folder, a box,
// keys, a time in words, several lines, a number, yes or no, or text.
Item {
    id: q
    property string type: "text"   // folder | box | keys | when | lines | number | toggle | network | drive | text
    property var value: ""
    property string was: ""
    property string chooseKey: ""
    property bool inSidebar: false
    signal answered(var value)
    readonly property var t: Theme.t
    readonly property color ink: inSidebar ? t.sideText : Theme.c.text
    readonly property color muted: inSidebar ? t.sideMuted : Theme.c.muted
    implicitHeight: col.height
    height: implicitHeight

    function plain(v) { return v === undefined || v === null ? "" : String(v) }
    onValueChanged: if (field.text !== plain(value)) field.text = plain(value)
    Component.onCompleted: { field.text = plain(value); lines.text = plain(value) }

    Connections {
        target: Workflows
        function onChosen(purpose, paths) { if (purpose === "q:" + q.chooseKey) q.answered(paths[0]) }
    }

    Column {
        id: col
        width: parent.width
        spacing: 5

        // Most: one line, with Choose… for a folder
        Row {
            visible: ["folder", "keys", "when", "number", "network", "drive", "text"].indexOf(q.type) >= 0
                     || (q.type === "box" && Workflows.boxes.length === 0)
            width: parent.width
            spacing: 6
            Field {
                id: field
                width: parent.width - (choose.visible ? choose.width + 6 : 0)
                mono: q.type === "keys" || q.type === "folder"
                placeholder: q.type === "keys" ? "Super+Alt+T" : q.type === "network" ? qsTr("The network’s name")
                           : q.type === "drive" ? qsTr("Any drive") : q.type === "box" ? qsTr("The box’s name") : ""
                onEdited: q.answered(q.type === "number" ? Number(text.replace(",", ".")) : text)
            }
            PushButton {
                id: choose
                visible: q.type === "folder"
                text: qsTr("Choose…")
                onClicked: Workflows.choose("q:" + q.chooseKey, qsTr("Choose a folder"), true, false, Workflows.folderPath(q.plain(q.value) || "~"))
            }
        }
        // Keys, as the keyboard has them
        Row {
            visible: q.type === "keys" && q.plain(q.value) !== ""
            spacing: 4
            Repeater {
                model: q.type === "keys" ? q.plain(q.value).split("+").filter((k) => k !== "") : []
                delegate: KeyCap { required property string modelData; text: modelData; size: 11 }
            }
        }
        // A time in words: what Zirah Jobs understood
        Row {
            readonly property var check: q.type === "when" ? Workflows.editor.checkWhen(q.plain(q.value)) : ({})
            visible: q.type === "when"
            spacing: 5
            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: parent.check.ok ? Icons.check : Icons.warn; size: 12; lineWidth: 2.4; color: Tokens.toneInk(parent.check.ok ? "ok" : "warn") }
            Text {
                width: q.width - 20; elide: Text.ElideRight
                text: parent.check.ok ? qsTr("Zirah Jobs understood: %1").arg(parent.check.understood) : (parent.check.why || "")
                color: Tokens.toneInk(parent.check.ok ? "ok" : "warn"); font.pixelSize: Theme.fs(11); font.family: q.t.font
            }
        }
        // A box: Lockers' own, to pick from
        Flow {
            visible: q.type === "box" && Workflows.boxes.length > 0
            width: parent.width
            spacing: 6
            Repeater {
                model: q.type === "box" ? Workflows.boxes : []
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool on: modelData.name === q.plain(q.value)
                    width: boxRow.width + 18; height: 28
                    radius: Tokens.square ? 0 : 7
                    color: on ? (Tokens.mono ? Tokens.ink : Tokens.rgba(q.t.accent, Tokens.dark ? 0.3 : 0.12)) : Theme.c.card
                    border.width: on ? 2 : 1
                    border.color: on ? (Tokens.mono ? Tokens.ink : q.t.accent) : Theme.c.cardBorder
                    Row {
                        id: boxRow
                        anchors.centerIn: parent
                        spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Icons.box; size: 13; lineWidth: 2; color: parent.parent.on && Tokens.mono ? Tokens.paper : Theme.c.text }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.name; color: parent.parent.on && Tokens.mono ? Tokens.paper : Theme.c.text; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: q.t.font }
                        Text { visible: (modelData.system || "") !== ""; anchors.verticalCenter: parent.verticalCenter; text: modelData.system || ""; color: parent.parent.on && Tokens.mono ? Tokens.paper : Theme.c.muted; font.pixelSize: Theme.fs(11); font.family: q.t.font }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: q.answered(parent.modelData.name) }
                }
            }
        }
        Text {
            visible: q.type === "box" && Workflows.boxes.length === 0
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("No Linux boxes yet: make one in Zirah Lockers, or type its name.")
            color: q.muted; font.pixelSize: Theme.fs(11); font.family: q.t.font
        }
        // Several lines
        Rectangle {
            visible: q.type === "lines"
            width: parent.width; height: Math.max(64, lines.contentHeight + 14)
            radius: Math.min(q.t.pRadius, 7)
            color: Theme.c.sBg; border.width: 1; border.color: lines.activeFocus ? q.t.accent : Theme.c.sBorder
            TextEdit {
                id: lines
                x: 8; y: 7; width: parent.width - 16
                wrapMode: TextEdit.Wrap
                color: Theme.c.sText; font.pixelSize: Theme.fs(12.5); font.family: q.t.monoFont || "monospace"
                selectByMouse: true
                onTextChanged: if (activeFocus) q.answered(text)
            }
        }
        // Yes or no
        Item {
            visible: q.type === "toggle"
            width: parent.width; height: 24
            Toggle { id: tog; anchors.verticalCenter: parent.verticalCenter; checked: q.value === true || q.value === "true"; onToggled: (on) => q.answered(on) }
            Text { x: tog.width + 8; anchors.verticalCenter: parent.verticalCenter; text: tog.checked ? qsTr("Yes") : qsTr("No"); color: q.ink; font.pixelSize: Theme.fs(12.5); font.family: q.t.font }
        }
        Text {
            visible: q.was !== ""
            width: parent.width; elide: Text.ElideMiddle
            text: qsTr("Theirs was %1").arg(q.was)
            color: q.muted; font.pixelSize: Theme.fs(11); font.family: q.t.font
        }
    }
}
