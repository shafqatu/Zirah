import QtQuick
import Zirah.Ui

// Two pictures in one place, the older left of a line and the one from now
// right of it; the line goes where it's dragged.
Item {
    id: wipe
    property string thenSource: ""      // "" while only now is shown
    property string nowSource: ""
    property string thenName: ""
    property real at: 0.5
    readonly property var t: Theme.t
    readonly property bool both: thenSource !== ""
    readonly property real line: both ? Math.round(width * at) : 0
    activeFocusOnTab: both
    Keys.onLeftPressed: at = Math.max(0, at - 0.05)
    Keys.onRightPressed: at = Math.min(1, at + 0.05)
    Accessible.role: both ? Accessible.Slider : Accessible.Graphic
    Accessible.name: both ? qsTr("Slide between the older picture and now") : qsTr("The picture now")

    component Picture: Item {
        property alias source: image.source
        readonly property alias ready: image.status
        Rectangle {   // (a picture that's clear in places lies on white)
            anchors.centerIn: parent
            width: image.paintedWidth - 2; height: image.paintedHeight - 2
            visible: image.status === Image.Ready
            color: "#FFFFFF"
        }
        Image {
            id: image
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            sourceSize: Qt.size(1600, 1600)
        }
    }
    Rectangle { anchors.fill: parent; radius: wipe.t.appRadius === 0 ? 0 : 4; color: "#14171C"; border.width: 1; border.color: wipe.t.style === "mono" ? wipe.t.cText : wipe.t.panelBorder }
    Item {
        anchors.fill: parent; anchors.margins: 1
        clip: true
        Item {   // the older one, up to the line
            visible: wipe.both
            width: wipe.line; height: parent.height
            clip: true
            Picture { width: wipe.width - 2; height: parent.height; source: wipe.thenSource }
        }
        Item {
            x: wipe.line; width: parent.width - x; height: parent.height
            clip: true
            Picture { x: -wipe.line; width: wipe.width - 2; height: parent.height; source: wipe.nowSource }
        }
    }
    Rectangle {
        visible: wipe.both
        x: wipe.line - 1.5; width: 3; height: parent.height
        color: "#FFFFFF"; border.width: 0
        Rectangle { x: -1; width: 1; height: parent.height; color: Qt.rgba(0, 0, 0, 0.5) }
        Rectangle { x: 3; width: 1; height: parent.height; color: Qt.rgba(0, 0, 0, 0.5) }
        Rectangle {
            id: knob
            anchors.centerIn: parent
            width: 38; height: 38; radius: wipe.t.style === "mono" ? 0 : 19
            color: "#FFFFFF"
            border.width: wipe.activeFocus ? 3 : 1
            border.color: wipe.activeFocus ? (wipe.t.style === "mono" ? "#000000" : wipe.t.accent) : Qt.rgba(0, 0, 0, 0.5)
            PathIcon { anchors.centerIn: parent; size: 22; lineWidth: 2.3; color: "#111111"; path: "M9 7l-5 5l5 5 M15 7l5 5l-5 5" }
            // (the line's knob: the drag's MouseArea above takes no hover)
            HoverHandler { id: knobHover }
            HoverTip { target: knob; hovered: knobHover.hovered; text: qsTr("Slide between the older picture and now") }
        }
    }
    component Tag: Rectangle {
        property alias text: words.text
        y: 10; width: words.implicitWidth + 20; height: words.implicitHeight + 8
        radius: wipe.t.appRadius === 0 ? 0 : height / 2
        color: Qt.rgba(0, 0, 0, 0.72)
        Text { id: words; anchors.centerIn: parent; color: "#FFFFFF"; font.family: wipe.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
    }
    Tag { visible: wipe.both && wipe.line > 40; x: 10; text: wipe.thenName }
    Tag { anchors.right: parent.right; anchors.rightMargin: 10; visible: !wipe.both || wipe.width - wipe.line > 40; text: qsTr("Now") }
    MouseArea {
        anchors.fill: parent
        enabled: wipe.both
        preventStealing: true
        cursorShape: wipe.both ? Qt.SizeHorCursor : Qt.ArrowCursor
        onPressed: (e) => { wipe.forceActiveFocus(); wipe.at = Math.max(0, Math.min(1, e.x / width)) }
        onPositionChanged: (e) => { if (pressed) wipe.at = Math.max(0, Math.min(1, e.x / width)) }
    }
}
