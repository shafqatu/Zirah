import QtQuick
import Zirah.Ui
import Zirah.Files

// Renaming several at once: find and replace, number them ("Holiday 01,
// Holiday 02…") or add text before or after their names. The new names show
// as you type, a clash in red; extensions stay as they are. Undo puts them
// all back.
Item {
    id: dialog
    anchors.fill: parent
    visible: false
    z: 110
    property var paths: []
    property string mode: "replace"
    property var preview: []
    readonly property bool clashes: preview.some(p => p.clash !== "")
    readonly property int changing: preview.filter(p => !p.same).length
    signal closed()
    signal done(string text)
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0

    function ask(list) {
        paths = list
        mode = "replace"
        findField.text = ""; replaceField.text = ""; baseField.text = ""; addField.text = ""
        startField.text = "1"
        where = "after"
        matchCase = false
        update()
        visible = true
        findField.input.forceActiveFocus()
    }
    function close() { visible = false; closed() }
    property string where: "after"
    property bool matchCase: false
    function spec() {
        return { mode: mode, find: findField.text, replace: replaceField.text, matchCase: matchCase,
                 base: baseField.text, start: parseInt(startField.text) || 0, digits: Math.max(2, String(paths.length).length),
                 text: addField.text, where: where }
    }
    function update() { preview = FileOps.renamePreview(paths, spec()) }
    function go() {
        if (clashes || changing === 0) return
        const why = FileOps.renameMany(paths, spec())
        close()
        done(why || (changing === 1 ? qsTr("Renamed 1 item.") : qsTr("Renamed %1 items.").arg(changing)))
    }
    onModeChanged: update()
    onWhereChanged: update()
    onMatchCaseChanged: update()

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(520, dialog.width - 40)
        height: col.implicitHeight + 40
        Keys.onEscapePressed: dialog.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text

        Column {
            id: col
            x: 20; y: 20
            width: parent.width - 40
            spacing: 14
            Text {
                id: title
                text: qsTr("Rename %1 items").arg(dialog.paths.length)
                color: dialog.t.text
                font.family: dialog.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
            }
            Segmented {
                options: [{ label: qsTr("Find and replace"), value: "replace" }, { label: qsTr("Number them"), value: "number" },
                          { label: qsTr("Add text"), value: "add" }]
                current: dialog.mode
                fontSize: 12.5
                onPicked: (v) => dialog.mode = v
            }

            // ---- the ways ----
            Column {
                visible: dialog.mode === "replace"
                width: parent.width
                spacing: 8
                Row {
                    width: parent.width
                    spacing: 8
                    Field { id: findField; width: (parent.width - 8) / 2; placeholder: qsTr("Find"); name: qsTr("Find"); onEdited: dialog.update(); onAccepted: dialog.go() }
                    Field { id: replaceField; width: (parent.width - 8) / 2; placeholder: qsTr("Replace with"); name: qsTr("Replace with"); onEdited: dialog.update(); onAccepted: dialog.go() }
                }
                Row {
                    spacing: 8
                    Toggle { anchors.verticalCenter: parent.verticalCenter; checked: dialog.matchCase; onToggled: (on) => dialog.matchCase = on }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Match capitals"); color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5) }
                }
            }
            Row {
                visible: dialog.mode === "number"
                width: parent.width
                spacing: 8
                Field { id: baseField; width: parent.width - 8 - 90; placeholder: qsTr("Name (or leave empty to keep each name)"); name: qsTr("Name"); onEdited: dialog.update(); onAccepted: dialog.go() }
                Field { id: startField; width: 90; placeholder: qsTr("From"); name: qsTr("Start at"); onEdited: dialog.update(); onAccepted: dialog.go() }
            }
            Column {
                visible: dialog.mode === "add"
                width: parent.width
                spacing: 8
                Field { id: addField; width: parent.width; placeholder: qsTr("Text to add"); name: qsTr("Text to add"); onEdited: dialog.update(); onAccepted: dialog.go() }
                Segmented {
                    options: [{ label: qsTr("Before the name"), value: "before" }, { label: qsTr("After the name"), value: "after" }]
                    current: dialog.where
                    onPicked: (v) => dialog.where = v
                }
            }

            // ---- before and after ----
            Rectangle {
                width: parent.width
                height: Math.min(previewList.contentHeight + 16, 240)
                radius: dialog.square ? 0 : 8
                color: dialog.mono ? "transparent" : (dialog.t.dark ? Qt.rgba(0, 0, 0, 0.2) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.035))
                border.width: 1; border.color: dialog.t.divider
                ListView {
                    id: previewList
                    anchors.fill: parent; anchors.margins: 8
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: dialog.preview
                    delegate: Item {
                        required property var modelData
                        width: previewList.width; height: Math.max(24, Theme.fs(12.5) + 10)
                        Text {
                            width: parent.width * 0.42
                            anchors.verticalCenter: parent.verticalCenter
                            elide: Text.ElideMiddle
                            text: parent.modelData.from
                            color: dialog.t.muted
                            font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        PathIcon {
                            x: parent.width * 0.44; anchors.verticalCenter: parent.verticalCenter
                            size: 12; lineWidth: 2; path: "M5 12h14 M13 6l6 6l-6 6"
                            color: dialog.t.muted
                        }
                        Text {
                            x: parent.width * 0.44 + 20
                            width: parent.width - x
                            anchors.verticalCenter: parent.verticalCenter
                            elide: Text.ElideMiddle
                            text: parent.modelData.clash ? parent.modelData.to + "  (" + parent.modelData.clash + ")" : parent.modelData.to
                            color: parent.modelData.clash ? (dialog.mono ? dialog.t.text : dialog.t.danger) : (parent.modelData.same ? dialog.t.muted : dialog.t.text)
                            font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
                            font.weight: parent.modelData.same ? Font.Normal : Font.DemiBold
                            font.underline: dialog.mono && parent.modelData.clash !== ""
                        }
                    }
                }
            }

            Item {
                width: parent.width; height: buttons.height
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: dialog.clashes ? qsTr("Some names clash.") : dialog.changing === 0 ? qsTr("Nothing changes yet.") : ""
                    color: dialog.clashes && !dialog.mono ? dialog.t.danger : dialog.t.muted
                    font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Row {
                    id: buttons
                    anchors.right: parent.right
                    spacing: 8
                    FButton { text: qsTr("Cancel"); onClicked: dialog.close() }
                    FButton {
                        text: dialog.changing > 0 ? qsTr("Rename %1").arg(dialog.changing) : qsTr("Rename")
                        primary: true
                        enabled: !dialog.clashes && dialog.changing > 0
                        onClicked: dialog.go()
                    }
                }
            }
        }
    }
}
