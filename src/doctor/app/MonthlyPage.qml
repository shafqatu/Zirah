import QtQuick
import Zirah.Ui
import Zirah.Doctor

// The monthly check-up (board DoctorAround › Monthly): off until it's turned
// on (pick P1); once a month it only looks, and tells through the weekly
// report's "Worth a look" (pick P2). A timer, not a service.
DocPage {
    id: page
    title: qsTr("The monthly check-up")
    text: qsTr("Optional and quiet: once a month Doctor looks the computer over, and tells you only if something is worth your time.")
    move: "watch"
    showDoctor: false
    back: "checkup"
    backLabel: qsTr("Check-up")
    readonly property bool side: innerWidth > 780

    component Row2: Item {
        id: setRow
        property string title: ""
        property string detail: ""
        default property alias control: holder.data
        width: parent ? parent.width : 0
        height: Math.max(words.height, holder.childrenRect.height) + 22
        Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
        Column {
            id: words
            y: 11
            width: parent.width - holder.childrenRect.width - 16
            spacing: 1
            Text { width: parent.width; text: setRow.title; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text { width: parent.width; text: setRow.detail; wrapMode: Text.Wrap; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
        Item {
            id: holder
            anchors.right: parent.right
            y: 11 + Math.max(0, (words.height - childrenRect.height) / 2)
            width: childrenRect.width; height: childrenRect.height
        }
    }

    Flow {
        width: page.innerWidth
        spacing: 12

        // ---- the settings ----
        DocCard {
            width: page.side ? page.innerWidth - preview.width - 12 : page.innerWidth
            padding: 18
            spacing: 0
            Item {
                width: parent.width; height: 76
                Rectangle {
                    x: 5; y: 8; width: 60; height: 60
                    radius: DoctorLook.square ? 0 : 30
                    color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.hues.doc.soft
                    border.width: DoctorLook.mono ? 1 : 0; border.color: DoctorLook.ink
                }
                ProfessorCorner { y: 3; size: 70; move: "watch" }
                Column {
                    x: 82; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - onSwitch.width - 14
                    spacing: 2
                    Text { text: qsTr("Monthly check-up"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold }
                    Text {
                        width: parent.width
                        text: Monthly.on ? qsTr("On. It only looks: every fix still waits for you. Next: %1.").arg(Monthly.next)
                                         : qsTr("Off until you turn it on. It only looks: every fix still waits for you.")
                        wrapMode: Text.Wrap
                        color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                Toggle {
                    id: onSwitch
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    name: qsTr("Monthly check-up")
                    checked: Monthly.on
                    enabled: !Monthly.busy
                    onToggled: (on) => Monthly.setOn(on)
                }
            }
            Row2 {
                title: qsTr("When")
                detail: qsTr("If the computer is asleep or off then, the next time it’s on")
                Row {
                    spacing: 8
                    Dropdown {
                        width: 190
                        menu: menuPopup
                        options: Monthly.days
                        current: Monthly.day
                        fontSize: 12.5
                        onPicked: (v) => Monthly.setDay(v)
                    }
                    Dropdown {
                        width: 92
                        menu: menuPopup
                        options: Monthly.hours
                        current: Monthly.hour
                        fontSize: 12.5
                        onPicked: (v) => Monthly.setHour(v)
                    }
                }
            }
            Row2 {
                title: qsTr("Only on mains power")
                detail: qsTr("On battery it waits for the charger")
                Toggle {
                    name: qsTr("Only on mains power")
                    checked: Monthly.mainsOnly
                    onToggled: (on) => Monthly.setMainsOnly(on)
                }
            }
            Row2 {
                title: qsTr("Quietly")
                detail: qsTr("It reads at the lowest priority, so a call, a film or a game isn’t slowed, and it doesn’t go online.")
                Text { text: qsTr("Always"); color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
            Item {
                width: parent.width; height: timerLine.height + 22
                Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
                Row {
                    id: timerLine
                    y: 11
                    width: parent.width
                    spacing: 8
                    PathIcon { size: 14; path: DoctorLook.icons.clock; color: DoctorLook.muted }
                    Text {
                        width: parent.width - 22
                        text: qsTr("A timer that wakes it once a month and stops when it’s done. Nothing stays running in the background.")
                        wrapMode: Text.Wrap
                        color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
            // The past check-ups, the monthly ones marked
            Column {
                width: parent.width
                spacing: 6
                topPadding: 10
                Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
                Text { topPadding: 4; text: qsTr("Past check-ups"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                Text {
                    visible: Checkup.past.length === 0
                    text: qsTr("None yet.")
                    color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Repeater {
                    model: Checkup.past.slice(0, 6)
                    delegate: Row {
                        required property var modelData
                        spacing: 10
                        Rectangle { width: 8; height: 8; radius: DoctorLook.square ? 0 : 4; color: DoctorLook.dotFill(modelData.tone); border.width: DoctorLook.dotRing(modelData.tone); border.color: DoctorLook.ink; anchors.verticalCenter: parent.verticalCenter }
                        Text { width: 64; text: modelData.day; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                        Text { text: modelData.words; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                        Text { visible: modelData.monthly; text: qsTr("monthly"); color: DoctorLook.hues.doc.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.italic: true }
                    }
                }
            }
        }

        // ---- how it tells you: a corner of the weekly report ----
        DocCard {
            id: preview
            width: page.side ? 300 : page.innerWidth
            padding: 16
            spacing: 10
            readonly property var shown: Checkup.findings.slice(0, 2)
            Text {
                width: parent.width
                text: qsTr("HOW IT TELLS YOU · THE WEEKLY REPORT")
                wrapMode: Text.Wrap
                color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold; font.letterSpacing: 0.6
            }
            Text {
                width: parent.width
                text: qsTr("It adds to the weekly report’s “Worth a look”, under its own heading. No notification of its own.")
                wrapMode: Text.Wrap
                color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
            Rectangle {
                width: parent.width
                height: inner.height + 20
                radius: DoctorLook.itemR
                color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.hues.doc.wash
                border.width: 1
                border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.hues.doc.line
                Column {
                    id: inner
                    x: 12; y: 10; width: parent.width - 24
                    spacing: 8
                    Row {
                        spacing: 8
                        Image {
                            width: 22; height: 22
                            source: "file:///usr/share/zirah/professor/doctor/icon-head-" + (DoctorLook.mono ? "pen" : "ink") + "-48.webp"
                            sourceSize: Qt.size(44, 44)
                            asynchronous: true
                        }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("From the monthly check-up"); color: DoctorLook.hues.doc.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                    }
                    Repeater {
                        model: preview.shown
                        delegate: Row {
                            required property var modelData
                            width: inner.width
                            spacing: 8
                            Rectangle { y: 5; width: 7; height: 7; radius: DoctorLook.square ? 0 : 3.5; color: DoctorLook.tone(modelData.tone).fill }
                            Text { width: parent.width - 15; text: modelData.title; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                        }
                    }
                    Text {
                        visible: preview.shown.length === 0
                        width: inner.width
                        text: qsTr("When it finds something worth your time, it shows here. When everything is fine, it says nothing.")
                        wrapMode: Text.Wrap
                        color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }
        }
    }
}
