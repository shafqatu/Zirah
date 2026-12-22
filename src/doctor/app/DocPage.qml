import QtQuick
import Zirah.Ui

// A page of Zirah Doctor: its title and a line under it, the doctor in the
// corner (small, on every page: pick S14), and what's on it, scrolling.
//   DocPage { title: qsTr("Space"); text: …; move: "reads"; say: …; Column { … } }
// `back` names the page a sub-page came from (Copies → Space): a link above the title.
Item {
    id: page
    property string title: ""
    property string text: ""
    property string move: "calm"           // the doctor's pose (branding/professor/doctor)
    property string say: ""                // what he says, in a bubble beside him
    property string back: ""               // a page id
    property string backLabel: ""
    property bool showHead: true           // a page with a head of its own (the check-up's front door) hides this one
    property bool showDoctor: true
    signal backClicked()
    // Right of the title, before the doctor: a button or two
    property alias tools: toolRow.data
    default property alias content: body.data
    readonly property real innerWidth: flick.width - 48
    readonly property alias flickable: flick
    function toTop() { flick.contentY = 0 }

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: column.height + 40
        boundsBehavior: Flickable.StopAtBounds
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
            }
        }
        Column {
            id: column
            x: 24; y: 20
            width: flick.width - 48
            spacing: 14
            Item {
                id: head
                visible: page.showHead
                width: parent.width
                height: visible ? Math.max(titles.height + (toolsBelow ? toolRow.height + 10 : 0), page.showDoctor ? (page.say !== "" ? 84 : 72) : 0) : 0
                // Beside the doctor (and his bubble); the buttons go under the title when beside it they'd squeeze it
                readonly property real room: width - (doctor.visible ? doctor.width : 0) - (bubble.visible ? bubble.width + 8 : 0) - 24
                readonly property bool toolsBelow: toolRow.width > 0 && room - toolRow.width < 300
                Column {
                    id: titles
                    width: head.room - (head.toolsBelow ? 0 : toolRow.width)
                    spacing: 3
                    Text {
                        visible: page.back !== ""
                        text: "‹ " + page.backLabel
                        color: DoctorLook.accent
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Link
                        Accessible.name: qsTr("Back to %1").arg(page.backLabel)
                        activeFocusOnTab: true
                        Keys.onReturnPressed: { page.backClicked(); Doctor.go(page.back) }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { page.backClicked(); Doctor.go(page.back) } }
                    }
                    Text {
                        width: parent.width
                        text: page.title
                        wrapMode: Text.Wrap
                        color: DoctorLook.text
                        font.family: Theme.t.brandFont || Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold
                        Accessible.role: Accessible.Heading
                    }
                    Text {
                        visible: text !== ""
                        width: parent.width
                        text: page.text
                        wrapMode: Text.Wrap
                        color: DoctorLook.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15
                    }
                }
                Row {
                    id: toolRow
                    x: head.toolsBelow ? 0 : head.room + 12 - width
                    y: head.toolsBelow ? titles.height + 10 : page.back !== "" ? 22 : 4
                    spacing: 8
                }
                Rectangle {
                    id: bubble
                    visible: page.say !== "" && page.showDoctor && head.width > 640
                    anchors.right: doctor.left; anchors.rightMargin: 6
                    anchors.verticalCenter: doctor.verticalCenter
                    width: Math.min(240, sayText.implicitWidth + 22)
                    height: sayText.height + 16
                    radius: DoctorLook.square ? 0 : 10
                    color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.hues.doc.wash
                    border.width: 1
                    border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.hues.doc.line
                    Text {
                        id: sayText
                        x: 11; y: 8
                        width: Math.min(218, implicitWidth)
                        text: page.say
                        wrapMode: Text.Wrap
                        color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.hues.doc.ink
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.italic: true
                    }
                }
                ProfessorCorner {
                    id: doctor
                    visible: page.showDoctor
                    anchors.right: parent.right
                    anchors.top: parent.top; anchors.topMargin: -6
                    size: 84
                    move: page.move
                }
            }
            Column {
                id: body
                width: parent.width
                spacing: 14
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 3 }
}
