import QtQuick
import Zirah.Ui
import Zirah.Shell

// One shortcut in a list on the sheet (ShortcutSheet.qml): its picture, what
// it does and its keys. The strip under the keyboard has the keys first.
Rectangle {
    id: row
    property var s: ({})             // { at, full, pic, caps }
    property bool keysFirst: false
    property bool pictures: true
    property bool searching: false
    property bool found: false
    property bool ring: true         // around one that's found
    property real px: 14
    property real keysWidth: 92
    signal pressed()
    readonly property bool can: (s.at || "") !== ""
    implicitHeight: Math.max(Theme.fs(keysFirst ? 30 : 33), label.implicitHeight + 8)
    radius: Theme.t.popRadius === 0 ? 0 : 6
    color: can && mouse.containsMouse ? Theme.t.hover : "transparent"
    border.width: searching && found && ring ? 2 : 0
    border.color: Theme.t.style === "mono" ? Theme.t.text : Theme.t.accent
    opacity: searching && !found ? 0.28 : 1
    SheetPic {
        id: pic
        visible: row.pictures && !row.keysFirst
        what: visible ? (row.s.pic || "") : ""
        ink: Theme.t.text
        px: 23
        anchors.verticalCenter: parent.verticalCenter
        x: 4 + (28 - width) / 2
    }
    Row {
        id: caps
        spacing: 3
        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 1
        x: row.keysFirst ? 0 : parent.width - width - 4
        Repeater {
            model: row.s.caps || []
            KeyCap { required property string modelData; text: modelData; size: 12 }
        }
    }
    // A long word beside three keys, with large text: a little smaller, not
    // under the keys
    TextMetrics {
        id: longest
        text: (row.s.full || "").split(" ").reduce((a, b) => b.length > a.length ? b : a, "")
        font.family: Theme.t.font; font.pixelSize: Theme.fs(row.px)
    }
    Text {
        id: label
        anchors.verticalCenter: parent.verticalCenter
        x: row.keysFirst ? Math.max(row.keysWidth, caps.width + 9) : row.pictures ? 40 : 4
        width: (row.keysFirst ? parent.width : caps.x - 8) - x
        text: row.s.full || ""
        wrapMode: Text.WordWrap
        maximumLineCount: 3
        elide: Text.ElideRight
        lineHeight: 0.95
        color: Theme.t.text
        font.family: Theme.t.font; font.pixelSize: Math.floor(Theme.fs(row.px) * Math.min(1, width / Math.max(1, longest.advanceWidth)))
    }
    Rectangle {
        anchors.fill: parent; visible: row.activeFocus
        radius: parent.radius; color: "transparent"
        border.width: 2; border.color: Theme.t.style === "mono" ? Theme.t.text : Theme.t.accent
    }
    Keys.onReturnPressed: pressed()
    Keys.onEnterPressed: pressed()
    Keys.onSpacePressed: pressed()
    Keys.onDownPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
    Keys.onUpPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: row.can
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: row.pressed()
    }
    Accessible.role: can ? Accessible.Button : Accessible.StaticText
    Accessible.name: (s.full || "") + ": " + (s.caps || []).join(" ")
}
