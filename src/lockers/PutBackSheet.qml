import QtQuick
import Zirah.Ui
import Zirah.Lockers

// Put back (or Bring back) a locker from one of its copies. Beside it is the
// safe way and the default: a new locker named after the copy's day, the one
// here untouched. In place asks once more. copy/putback.cpp does the work.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 85
    property string name: ""
    property var copy: null
    property string mode: "beside"
    readonly property var info: Copies.lockers ? Copies.locker(name) : ({})
    readonly property string kind: info.kind || "box"
    readonly property bool here: info.here !== false
    readonly property string newName: copy ? Copies.besideName(name, copy.time) : ""
    readonly property string day: copy ? Copies.dayWords(copy.time) : ""
    readonly property string when: copy ? Copies.whenWords(copy.time) : ""
    readonly property color hue: ({ box: "#8B5CF6", container: "#0EA5E9", project: "#16A34A", vm: "#0E7490" })[kind] || "#0F766E"
    readonly property string kindWord: ({ box: qsTr("box"), container: qsTr("container"), project: qsTr("project"), vm: qsTr("VM") })[kind] || ""
    property var confirm: null   // Main's ConfirmDialog

    function open(n, c) {
        if (!c) return
        name = n; copy = c; mode = "beside"
        visible = true
        card.forceActiveFocus()
    }
    function close() { visible = false }
    function go() {
        const m = here ? mode : "beside"
        if (m === "inPlace" && confirm) {
            confirm.ask(qsTr("Put %1 back in its place?").arg(name),
                        sheet.kind === "box" ? qsTr("%1 as it is now is removed, and its home folder goes to the Trash. What changed in it since the copy (%2) is lost.").arg(name).arg(when)
                        : sheet.kind === "vm" ? qsTr("%1 as it is now goes to the Trash, with what changed in it since the copy (%2).").arg(name).arg(when)
                        : qsTr("%1 as it is now is removed, with its saved data. What changed since the copy (%2) is lost.").arg(name).arg(when),
                        qsTr("Put back in its place"), () => { Copies.putBack(sheet.name, sheet.copy.id, "inPlace"); sheet.close() })
            return
        }
        Copies.putBack(name, copy.id, "beside")
        close()
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: sheet.close() }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(560, parent.width - 60)
        height: col.implicitHeight + 40
        focus: true
        Keys.onEscapePressed: sheet.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        MouseArea { anchors.fill: parent }   // clicks inside don't close it

        Column {
            id: col
            x: 20; y: 20; width: parent.width - 40
            spacing: 14

            Row {
                spacing: 12
                Rectangle {
                    width: 40; height: 40; radius: Look.square ? 0 : 10
                    color: Look.mono ? Look.paper : Look.heroOf(sheet.hue).soft
                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                    PathIcon { anchors.centerIn: parent; path: "M9 14L4 9l5-5 M4 9h10.5a5.5 5.5 0 0 1 0 11H11"; size: 20; lineWidth: 2.2; color: Look.mono ? Look.ink : Look.heroOf(sheet.hue).ink }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: col.width - 52
                    Text {
                        id: title
                        width: parent.width; elide: Text.ElideRight
                        text: sheet.here ? qsTr("Put back %1").arg(sheet.name) : qsTr("Bring back %1").arg(sheet.name)
                        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: qsTr("Copy: %1 · %2").arg(sheet.when).arg(Machines.niceSize(sheet.copy ? sheet.copy.bytes : 0))
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // Beside it, or in its place
            Row {
                visible: sheet.here
                width: parent.width
                spacing: 10
                Repeater {
                    model: [["beside", sheet.kind === "box" ? qsTr("As a new box beside it") : qsTr("As a new %1 beside it").arg(sheet.kindWord),
                             sheet.kind === "box" ? qsTr("Both stay. The copy’s apps come back as “Emacs (%1)” and so on.").arg(sheet.day)
                                                  : qsTr("Both stay. The copy is called %1.").arg(sheet.newName)],
                            ["inPlace", qsTr("In place of %1").arg(sheet.name), qsTr("%1 as it is now goes first, with what changed since that copy. Lockers asks once more.").arg(sheet.name)]]
                    delegate: Rectangle {
                        id: way
                        required property var modelData
                        readonly property bool on: sheet.mode === modelData[0]
                        width: (col.width - 10) / 2; height: 148   // room for a title that wraps, both the same
                        radius: Look.ir
                        color: on ? Look.accentSoft : Look.cardSolid
                        border.width: on ? 2 : 1; border.color: on ? Look.accent : Look.cardBorder
                        // A small picture: the two lockers side by side, or one taking the other's place
                        Row {
                            x: 12; y: 12
                            spacing: 8
                            Repeater {
                                model: way.modelData[0] === "beside" ? [sheet.name, sheet.newName] : [sheet.name]
                                delegate: Rectangle {
                                    required property var modelData
                                    required property int index
                                    readonly property bool copyOne: way.modelData[0] === "inPlace" || index === 1
                                    width: way.modelData[0] === "beside" ? (way.width - 32) / 2 : way.width - 24; height: 36
                                    radius: Look.square ? 0 : 7
                                    color: copyOne ? (Look.mono ? Look.paper : Look.heroOf(sheet.hue).soft) : Look.card
                                    border.width: copyOne ? 1.5 : 1
                                    border.color: copyOne ? (Look.mono ? Look.ink : Look.heroOf(sheet.hue).border) : Look.cardBorder
                                    Text {
                                        anchors.centerIn: parent; width: parent.width - 12; elide: Text.ElideMiddle; horizontalAlignment: Text.AlignHCenter
                                        text: parent.modelData
                                        color: parent.copyOne ? (Look.mono ? Look.ink : Look.heroOf(sheet.hue).ink) : Theme.c.muted
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                    }
                                }
                            }
                        }
                        Column {
                            id: wayCol
                            x: 12; y: 58; width: parent.width - 24
                            spacing: 3
                            // The chip goes under the title when they don't fit side by side
                            Flow {
                                width: parent.width
                                spacing: 6
                                Text { text: way.modelData[1]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Pill { visible: way.modelData[0] === "beside"; text: qsTr("Safest"); tone: "ok"; fontSize: 10 }
                            }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: way.modelData[2]; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: sheet.mode = way.modelData[0] }
                    }
                }
            }

            // What happens
            Column {
                width: parent.width
                spacing: 0
                Repeater {
                    model: {
                        const n = sheet.here && sheet.mode === "beside" ? sheet.newName : sheet.name
                        const fetch = [qsTr("Fetch the copy"), qsTr("from %1, checked as it comes").arg(Copies.where || qsTr("the backup"))]
                        if (sheet.kind === "box") return [fetch, [qsTr("Make the box from it"), qsTr("podman import with its saved settings: nothing downloaded")],
                                                          [qsTr("Put its home folder back"), qsTr("as Linux files › %1").arg(n)],
                                                          [qsTr("Bring its apps back"), qsTr("to search and the dock, with its switches as they were")]]
                        if (sheet.kind === "vm") return [fetch, [qsTr("Put its folder back"), qsTr("as Virtual machines › %1").arg(n)],
                                                         [qsTr("Make its disk"), qsTr("from the copy, as it was then")],
                                                         [qsTr("Its security chip"), qsTr("and firmware settings come too")]]
                        if (sheet.kind === "project") return [fetch, [qsTr("Put its folder back"), qsTr("the compose file and what’s beside it")],
                                                              [qsTr("Put its saved data back"), qsTr("named for %1").arg(n)], [qsTr("Make its containers"), qsTr("with compose; images come from where they came from")]]
                        return [fetch, [qsTr("Its image"), qsTr("here already, kept in the copy, or fetched again by its exact version")],
                                [qsTr("Put its saved data back"), qsTr("named for %1").arg(n)], [qsTr("Make the container"), qsTr("as it was made: ports, variables, folders")]]
                    }
                    delegate: Item {
                        required property var modelData
                        required property int index
                        width: col.width; height: 40
                        Rectangle { visible: index > 0; width: parent.width; height: 1; color: Look.line }
                        Rectangle {
                            x: 0; anchors.verticalCenter: parent.verticalCenter
                            width: 22; height: 22; radius: Look.square ? 0 : 11
                            color: Look.mono ? Look.paper : Look.heroOf(sheet.hue).soft
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            Text { anchors.centerIn: parent; text: String(index + 1); color: Look.mono ? Look.ink : Look.heroOf(sheet.hue).ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                        }
                        Text {
                            x: 34; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 34; elide: Text.ElideRight
                            textFormat: Text.StyledText
                            text: "<b>" + modelData[0] + "</b> · " + modelData[1]
                            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }

            Item {
                width: parent.width; height: 34
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { text: qsTr("Cancel"); onClicked: sheet.close() }
                    PushButton {
                        primary: true
                        text: !sheet.here ? qsTr("Bring back %1").arg(sheet.name)
                              : sheet.mode === "beside" ? (sheet.kind === "box" ? qsTr("Put back as a new box") : qsTr("Put back beside it"))
                              : qsTr("Put back in its place…")
                        enabled: !Copies.busy
                        onClicked: sheet.go()
                    }
                }
            }
        }
    }
}
