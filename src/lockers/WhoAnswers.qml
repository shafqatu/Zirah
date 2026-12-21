import QtQuick
import Zirah.Ui
import Zirah.Lockers

// "Who answers git?": a command Zirah has too, or that several boxes have.
// What each one brings, side by side; nothing changes until it's chosen.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 85
    property string command: ""
    readonly property var info: command !== "" && BoxCommands.total >= 0 ? BoxCommands.one(command) : ({ ways: [] })
    property string pick: ""
    readonly property var now: (info.ways || []).find(w => w.on)
    readonly property bool git: ["git", "ssh", "scp", "gpg"].indexOf(command) >= 0

    function open(c) {
        command = c
        const w = (info.ways || []).find(x => x.on)
        pick = w ? w.box : info.zirah ? "" : (info.ways[0] || { box: "" }).box
        visible = true
        card.forceActiveFocus()
    }
    function close() { visible = false }
    function go() { if (!now || now.box !== pick) BoxCommands.choose(command, pick); close() }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: sheet.close() }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(680, parent.width - 60)
        height: col.implicitHeight + 40
        focus: true
        Keys.onEscapePressed: sheet.close()
        Keys.onReturnPressed: sheet.go()
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        MouseArea { anchors.fill: parent }

        Column {
            id: col
            x: 20; y: 20; width: parent.width - 40
            spacing: 14
            Column {
                width: parent.width
                spacing: 3
                Text { id: title; width: parent.width; elide: Text.ElideRight; text: qsTr("Who answers %1?").arg(sheet.command); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: sheet.info.zirah ? qsTr("When you type it in Zirah Terminal. Zirah’s own apps keep using Zirah’s.") : qsTr("When you type it in Zirah Terminal.")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            Flickable {
                width: parent.width; height: ways.height
                contentWidth: ways.width
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Row {
                    id: ways
                    spacing: 10
                    // All as tall as the one with the most to say
                    readonly property real tall: { let m = 0; for (let i = 0; i < wayRep.count; ++i) { const it = wayRep.itemAt(i); if (it) m = Math.max(m, it.need) } return m }
                    Repeater {
                        id: wayRep
                        model: sheet.info.ways || []
                        delegate: Rectangle {
                            id: way
                            required property var modelData
                            readonly property bool on: modelData.box === sheet.pick
                            readonly property var facts: modelData.box === ""
                                ? (sheet.git ? [[true, qsTr("Knows your name and settings")], [true, qsTr("Uses your keys and sign-ins")], [true, qsTr("Updated with Zirah")]]
                                             : [[true, qsTr("Uses your own settings")], [true, qsTr("Works in every folder")], [true, qsTr("Updated with Zirah")]])
                                : (modelData.newer ? [[true, modelData.newest ? qsTr("Newest") : qsTr("Newer")]] : []).concat([[!sheet.info.zirah, qsTr("Its own settings")], sheet.git ? [false, qsTr("None of your keys")] : [true, qsTr("Opens only the folder you’re in")]])
                            width: Math.max(160, (col.width - 10 * ((sheet.info.ways || []).length - 1)) / Math.max(1, (sheet.info.ways || []).length))
                            readonly property real need: wayCol.implicitHeight + 28
                            height: ways.tall
                            radius: Look.ir + 2
                            color: on ? (Look.mono ? Look.paper : Look.accentSoft) : Look.card
                            border.width: on ? 2 : 1
                            border.color: on ? Look.accent : Look.cardBorder
                            Column {
                                id: wayCol
                                x: 14; y: 14; width: parent.width - 28
                                spacing: 9
                                Item {
                                    width: parent.width; height: 46
                                    WhoTile { size: 46; box: way.modelData.box }
                                    Rectangle {
                                        anchors.right: parent.right; width: 18; height: 18; radius: Look.mono || !Look.square ? 9 : 0
                                        color: "transparent"
                                        border.width: 1.5; border.color: way.on ? Look.accent : Theme.c.muted
                                        Rectangle { visible: way.on; anchors.centerIn: parent; width: 9; height: 9; radius: parent.radius / 2; color: Look.accent }
                                    }
                                }
                                Column {
                                    width: parent.width
                                    spacing: 1
                                    Text { width: parent.width; elide: Text.ElideRight; text: way.modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                                    Text { width: parent.width; elide: Text.ElideRight; text: (sheet.command + " " + (way.modelData.version || "")).trim(); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                                }
                                Column {
                                    width: parent.width
                                    spacing: 5
                                    Repeater {
                                        model: way.facts
                                        delegate: Row {
                                            required property var modelData
                                            spacing: 7
                                            PathIcon { property bool upright: true; y: 2; path: modelData[0] ? Look.icons.ok : Look.icons.x; size: 12; lineWidth: 2.8; color: modelData[0] ? Look.tone("ok").ink : Look.tone("bad").ink }
                                            Text { width: wayCol.width - 19; wrapMode: Text.Wrap; text: modelData[1]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                                        }
                                    }
                                }
                            }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: sheet.pick = way.modelData.box; onDoubleClicked: { sheet.pick = way.modelData.box; sheet.go() } }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: way.modelData.name
                            Accessible.checked: way.on
                            Accessible.onPressAction: sheet.pick = way.modelData.box
                        }
                    }
                }
            }
            Rectangle {
                visible: sheet.info.zirah === true
                width: parent.width; height: warnText.implicitHeight + 22
                radius: Look.ir
                color: Look.tone("warn").soft
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                PathIcon { x: 13; y: 12; path: Look.icons.warn; size: 17; lineWidth: 2.1; color: Look.tone("warn").ink }
                Text {
                    id: warnText
                    x: 40; y: 11; width: parent.width - 54; wrapMode: Text.Wrap
                    text: sheet.git ? qsTr("A box has its own home, so its %1 starts without your name, your settings and your saved sign-ins. For most people Zirah’s is the right one.").arg(sheet.command)
                                    : qsTr("A box has its own home, so its %1 starts without your settings, and it opens only the folder you are in. For most people Zirah’s is the right one.").arg(sheet.command)
                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
                }
            }
            Item {
                width: parent.width; height: 32
                Text {
                    anchors.left: parent.left; anchors.right: buttons.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight
                    readonly property var other: (sheet.info.ways || []).find(w => w.box !== "" && !w.on) || (sheet.info.ways || []).find(w => w.box !== "")
                    visible: !!other
                    text: qsTr("Just for once: %1").arg("box " + (other ? other.box : "") + " " + sheet.command)
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
                Row {
                    id: buttons
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { text: qsTr("Cancel"); onClicked: sheet.close() }
                    PushButton {
                        primary: true
                        text: sheet.now && sheet.now.box === sheet.pick ? (sheet.pick === "" ? qsTr("Keep Zirah’s") : qsTr("Keep %1’s").arg(sheet.pick))
                                                                        : (sheet.pick === "" ? qsTr("Use Zirah’s") : qsTr("Use %1’s").arg(sheet.pick))
                        onClicked: sheet.go()
                    }
                }
            }
        }
    }
}
