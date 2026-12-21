import QtQuick
import Zirah.Ui

// The report exactly as it goes, in the makers' English and always from the
// left, its tags marked. Words can be selected, to be taken out.
Rectangle {
    id: paper
    property string text: ""
    readonly property string picked: page.selectedText
    readonly property var c: Theme.c
    function unselect() { page.deselect() }
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true
    radius: Look.boxR
    color: Look.mono ? Look.paper : Look.dk ? Qt.rgba(0, 0, 0, 0.18) : Look.classic ? c.fieldBg : "#FFFDF7"
    border.width: 1
    border.color: Look.mono ? Look.ink : Look.dk ? Look.w(0.10) : Look.classic ? c.fieldBorder : "#EADFC8"
    clip: true
    Flickable {
        id: flick
        anchors.fill: parent; anchors.margins: 14
        contentWidth: width; contentHeight: page.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        TextEdit {
            id: page
            width: flick.width
            readOnly: true
            selectByMouse: true
            persistentSelection: true
            wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
            horizontalAlignment: TextEdit.AlignLeft
            textFormat: TextEdit.RichText
            text: Problems.marked(paper.text, Look.mono ? Look.paper : Look.dk ? "#5B4A1F" : "#FDE7B0", Look.mono ? Look.ink : Look.dk ? "#FDE68A" : "#7C4A03")
            color: paper.c.text
            selectionColor: paper.c.accent
            selectedTextColor: "#FFFFFF"
            font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(12)
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("The report as it goes")
            Accessible.description: paper.text
        }
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            enabled: flick.interactive
            onWheel: (e) => flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - (e.pixelDelta.y || e.angleDelta.y / 2)))
        }
    }
    ScrollBar { flickable: flick; visible: flick.interactive; anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: 6; bottom: parent.bottom; bottomMargin: 6 } }
}
