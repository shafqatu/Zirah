import QtQuick
import Zirah.Ui
import Zirah.Files

// The long job's card (copying, moving, unpacking, zipping), at the foot of
// the folder panel: what and where, a bar, how much of how much, the speed
// and the time left, the file it's on; pause and stop. It only shows when a
// job takes more than a moment, so a quick copy doesn't flash it.
Glass {
    id: panel
    kind: "menu"
    readonly property var job: FileOps.job
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    visible: job.active === true && job.seconds > 0.6
    width: 380
    height: column.implicitHeight + 28
    Accessible.role: Accessible.ProgressBar
    Accessible.name: job.title || ""
    Accessible.description: line.text

    readonly property string glyph: job.kind === "move" || job.kind === "undo" ? "M5 12h14 M13 6l6 6l-6 6"
                                  : job.kind === "extract" ? "M4 7h16v13H4z M4 7l2-3h12l2 3 M12 10v6 M9 13l3 3l3-3"
                                  : job.kind === "compress" ? "M4 7h16v13H4z M4 7l2-3h12l2 3 M12 16v-6 M9 13l3-3l3 3"
                                  : "M9 9h10v11H9z M15 9V5H5v11h4"
    // Round buttons: pause or carry on, stop
    component RoundButton: Rectangle {
        id: rb
        property string icon: ""
        property string label: ""
        property bool danger: false
        signal clicked()
        width: 30; height: 30; radius: panel.square ? 0 : 15
        color: rbMouse.pressed ? panel.t.press : rbMouse.containsMouse ? panel.t.hover : "transparent"
        border.width: panel.mono ? 1 : 0
        border.color: panel.t.text
        PathIcon {
            anchors.centerIn: parent
            size: 15; lineWidth: 2.2
            path: rb.icon
            color: rb.danger && rbMouse.containsMouse && !panel.mono ? panel.t.danger : panel.t.text
        }
        MouseArea { id: rbMouse; anchors.fill: parent; hoverEnabled: true; onClicked: rb.clicked() }
        HoverTip { target: rb; hovered: rbMouse.containsMouse; text: rb.label }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }

    // The ones that wait for it: more can be copied while this one goes on
    readonly property var next: FileOps.nextJobs
    Column {
        id: column
        x: 14; y: 14
        width: parent.width - 28
        spacing: 9

        Row {
            width: parent.width
            spacing: 11
            // What kind of job, in the accent's colour
            Rectangle {
                width: 34; height: 34
                radius: panel.square ? 0 : 10
                color: panel.mono ? "transparent" : Qt.rgba(Qt.color(panel.t.accent).r, Qt.color(panel.t.accent).g, Qt.color(panel.t.accent).b, panel.t.dark ? 0.24 : 0.13)
                border.width: panel.mono ? 1 : 0
                border.color: panel.t.text
                PathIcon {
                    anchors.centerIn: parent
                    size: 18; lineWidth: 1.9
                    path: panel.glyph
                    color: panel.mono ? panel.t.text : panel.t.accent
                }
            }
            Column {
                width: parent.width - 34 - 11 - buttons.width - 11
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: panel.job.title || ""
                    color: panel.t.text
                    font.family: panel.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    id: line
                    width: parent.width
                    elide: Text.ElideRight
                    text: panel.job.counting ? qsTr("Counting what to copy…")
                        : panel.job.finishing ? qsTr("Finishing… don’t take out the drive yet")
                        : panel.job.paused ? qsTr("Paused · %1").arg(panel.job.amount)
                        : [panel.job.amount, panel.job.speed ? "\u2066" + panel.job.speed + "\u2069" : ""].filter(x => !!x).join(" · ")
                    color: panel.t.muted
                    font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Row {
                id: buttons
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                RoundButton {
                    visible: !panel.job.finishing
                    icon: panel.job.paused ? "M8 5.5v13l10-6.5z" : "M8.5 5.5v13 M15.5 5.5v13"
                    label: panel.job.paused ? qsTr("Carry on") : qsTr("Pause")
                    onClicked: FileOps.pauseJob(!panel.job.paused)
                }
                RoundButton {
                    visible: !panel.job.finishing
                    icon: "M6.5 6.5l11 11 M17.5 6.5l-11 11"
                    label: qsTr("Stop")
                    danger: true
                    onClicked: FileOps.stopJob()
                }
            }
        }

        // The bar: a moving stripe while counting or finishing
        Rectangle {
            id: track
            width: parent.width; height: 6
            radius: panel.square ? 0 : 3
            clip: true
            color: panel.mono ? "transparent" : (panel.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.09))
            border.width: panel.mono ? 1 : 0
            border.color: panel.t.text
            readonly property bool unsure: panel.job.counting === true || panel.job.finishing === true
            Rectangle {
                visible: !track.unsure
                width: Math.max(track.height, track.width * (panel.job.fraction || 0)); height: parent.height
                radius: parent.radius
                color: panel.mono ? panel.t.text : (panel.job.paused ? panel.t.muted : panel.t.accent)
                Behavior on width { NumberAnimation { duration: Theme.durSlow } }
            }
            Rectangle {
                id: stripe
                visible: track.unsure
                width: track.width * 0.3; height: parent.height
                radius: parent.radius
                color: panel.mono ? panel.t.text : panel.t.accent
                NumberAnimation on x {
                    running: track.unsure && panel.visible && !Theme.reduceMotion
                    from: -stripe.width; to: track.width
                    duration: Theme.durRun; loops: Animation.Infinite; easing.type: Easing.InOutQuad
                }
            }
        }

        Item {
            width: parent.width
            height: Math.max(leftText.implicitHeight, currentText.implicitHeight)
            visible: !panel.job.counting && !panel.job.finishing
            Text {
                id: currentText
                width: parent.width - leftText.implicitWidth - 12
                elide: Text.ElideMiddle
                text: panel.job.current || ""
                color: panel.t.muted
                font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Text {
                id: leftText
                anchors.right: parent.right
                text: panel.job.paused ? "" : (panel.job.left || "")
                color: panel.t.text
                font.family: panel.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
        }
        Rectangle { visible: panel.next.length > 0; width: parent.width; height: 1; color: panel.mono ? panel.t.text : panel.t.divider }
        Column {
            visible: panel.next.length > 0
            width: parent.width
            Repeater {
                model: panel.next.slice(0, 3)
                delegate: Item {
                    id: later
                    required property string modelData
                    required property int index
                    width: parent.width; height: 28
                    Text {
                        width: parent.width - 34
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideMiddle
                        text: later.modelData
                        textFormat: Text.PlainText
                        color: panel.t.text
                        font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                    }
                    RoundButton {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: 26; height: 26
                        icon: "M6.5 6.5l11 11 M17.5 6.5l-11 11"
                        label: qsTr("Don’t copy these")
                        onClicked: FileOps.dropNext(later.index)
                    }
                }
            }
            Text {
                visible: panel.next.length > 3
                text: qsTr("and %1 more").arg(panel.next.length - 3)
                color: panel.t.muted
                font.family: panel.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
}
