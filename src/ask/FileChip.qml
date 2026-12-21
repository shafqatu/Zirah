import QtQuick
import Zirah.Ui

// A file (or handed text) on its way to the professor, as board AIWindow
// "Files" draws it: in the composer a card with the kind's colour, its name,
// what it is and how it's read, and × to take it back; above a question,
// a small pill (compact) saying what was read.
Item {
    id: chip
    // {name | label, kind, kindWord, bytes, pages, chars, state: reading|ok|failed, why, how: whole|parts}
    property var item: ({})
    property bool compact: false
    property bool removable: true
    signal removed()
    readonly property var look: Look.kindLook(item)
    readonly property bool failed: item.state === "failed"
    readonly property bool reading: item.state === "reading"
    readonly property bool partly: item.how === "parts"
    readonly property string name: item.name || item.label || ""
    implicitWidth: compact ? pill.implicitWidth : 280
    implicitHeight: compact ? 26 : 44
    Accessible.role: Accessible.StaticText
    Accessible.name: name + ", " + sub()

    // What the file is and how it's read: "PDF · 4 pages · read as text"
    function sub() {
        const i = item
        if (i.state === "failed") return i.why || qsTr("can’t be read")
        if (i.state === "reading") return qsTr("Reading on this computer…")
        const bits = [i.kind === "text" && !i.path ? qsTr("Selected text") : (i.kindWord || qsTr("File"))]
        if (i.pages > 1 && i.partWord === "page") bits.push(qsTr("%n pages", "", i.pages))
        else if (i.pages > 1 && i.partWord === "slide") bits.push(qsTr("%n slides", "", i.pages))
        else if (i.bytes > 0 && i.kind !== "photo") bits.push(Ask.bytes(i.bytes))
        else if (i.chars > 0 && !i.path) bits.push(Ask.chars(i.chars))
        if (compact) {
            if (i.kind === "photo") return qsTr("picture · words read")
            return bits.join(" · ")
        }
        if (i.how === "parts") bits.push(qsTr("too long: the parts that match go in"))
        else if (i.kind === "photo") return qsTr("Picture · the words in it are read here")
        else if (/\.pdf$/i.test(chip.name)) bits.push(qsTr("read as text"))
        return bits.join(" · ")
    }

    // ---- the pill above a question ----
    Rectangle {
        id: pill
        visible: chip.compact
        height: 26
        implicitWidth: pillRow.implicitWidth + 20
        width: Math.min(implicitWidth, chip.width > 0 ? chip.width : implicitWidth)
        radius: Look.square ? 0 : 7
        color: Look.tile
        border.width: 1
        border.color: Look.tileBorder
        Row {
            id: pillRow
            x: 10; anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; color: Look.ink; path: chip.look.icon }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: chip.name
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: chip.sub()
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }

    // ---- the card in the composer ----
    Rectangle {
        visible: !chip.compact
        anchors.fill: parent
        radius: Look.square ? 0 : 8
        color: chip.failed ? Look.tone("bad").soft : Look.tile
        border.width: 1
        border.color: chip.failed ? Look.tone("bad").line : Look.tileBorder
        Rectangle {
            id: tileIcon
            x: 8; anchors.verticalCenter: parent.verticalCenter
            width: 28; height: 28
            radius: Look.square ? 0 : 6
            color: chip.look.soft
            border.width: Look.mono ? 1 : 0; border.color: Look.ink
            PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 1.8; color: chip.failed ? Look.tone("bad").ink : chip.look.ink; path: chip.failed ? Look.icons.warn : chip.look.icon }
            // A slow breath while it's read (none with Reduce motion); no spinner
            SequentialAnimation on opacity {
                running: chip.reading && chip.visible && !Theme.reduceMotion
                loops: Animation.Infinite
                alwaysRunToEnd: true
                NumberAnimation { from: 1; to: 0.4; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                NumberAnimation { from: 0.4; to: 1; duration: Theme.durBreath; easing.type: Easing.InOutSine }
            }
        }
        Column {
            x: 44; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (chip.removable ? 34 : 10)
            spacing: 1
            Text {
                width: parent.width
                elide: Text.ElideMiddle
                text: chip.name
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: chip.sub()
                color: chip.failed ? Look.tone("bad").ink : chip.partly ? Look.tone("warn").ink : Look.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
            }
        }
        IconButton {
            id: closeButton
            objectName: "fileChipRemove"
            visible: chip.removable
            anchors.right: parent.right; anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: 24; implicitHeight: 24
            icon: Look.icons.x; iconSize: 12; color: Look.muted
            tip: qsTr("Take %1 back").arg(chip.name)
            onClicked: chip.removed()
        }
    }
}
