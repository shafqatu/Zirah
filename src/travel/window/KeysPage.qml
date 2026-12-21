import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// "Which keys do you need?": the passwords that come along; the rest wait.
StepPage {
    id: page
    property var win: null
    readonly property var plan: win.plan
    readonly property var here: Travel.passwords.filter((p) => page.plan.come[p.id])
    readonly property bool mailHere: here.some((p) => p.use === "mail")
    leastHeight: 520
    note: qsTr("Passkeys count as passwords here.")
    buttons: [
        PushButton { height: 32; text: qsTr("Back"); property string command: "back"; onClicked: page.win.run(command) },
        PushButton { height: 32; primary: true; enabled: Travel.passwordsRead; text: qsTr("Next: where it waits"); property string command: "next"; onClicked: page.win.run(command) }
    ]
    Component.onCompleted: { if (Travel.passwordsRead) plan.suggest(); else Travel.readPasswords() }
    Connections { target: Travel; function onPasswordsChanged() { page.plan.suggest() } }
    function bringAnother() { picker.open() }
    function toggle(id) {
        const c = Object.assign({}, plan.come)
        if (c[id]) delete c[id]
        else c[id] = true
        plan.come = c
    }
    StepHead {
        step: 2; title: qsTr("Which keys do you need?")
        text: !Travel.passwordsRead ? qsTr("The ones you don’t need wait at home with your files.")
            : page.plan.keysHome === 0 ? qsTr("They all come along.")
            : (page.plan.keysHere === 0 ? qsTr("All of them wait at home with your files.") : page.plan.keysHere === 1 ? qsTr("1 comes along.", "password") : qsTr("%n come along.", "passwords", page.plan.keysHere))
              + (page.plan.keysHere === 0 ? "" : " " + (page.plan.keysHome === 1 ? qsTr("The other one waits at home with your files.", "password") : qsTr("The other %n wait at home with your files.", "passwords", page.plan.keysHome)))
    }
    // Not opened yet
    ColumnLayout {
        visible: !Travel.passwordsRead
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 14
        Item { Layout.fillHeight: true }
        PathIcon { Layout.alignment: Qt.AlignHCenter; size: 46; lineWidth: 1.6; path: VirusLook.icons.lock; color: TravelLook.homeInk }
        Line { Layout.alignment: Qt.AlignHCenter; Layout.maximumWidth: 460; horizontalAlignment: Text.AlignHCenter; size: 14; text: Travel.passwordsProblem || qsTr("Your passwords are locked. Open them to choose which ones come along.") }
        PushButton { Layout.alignment: Qt.AlignHCenter; height: 32; primary: true; text: qsTr("Open them…"); property string command: "openPasswords"; onClicked: page.win.run(command) }
        LinkText { Layout.alignment: Qt.AlignHCenter; text: qsTr("Bring them all instead"); property string command: "bringAll"; onClicked: page.win.run(command) }
        Item { Layout.fillHeight: true }
    }
    RowLayout {
        visible: Travel.passwordsRead
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 18
        ColumnLayout {
            Layout.fillWidth: true; Layout.fillHeight: true
            spacing: 10
            Flickable {
                id: flick
                Layout.fillWidth: true; Layout.fillHeight: true
                contentWidth: width; contentHeight: grid.height
                interactive: contentHeight > height + 1
                boundsBehavior: Flickable.StopAtBounds
                clip: interactive
                Grid {
                    id: grid
                    columns: 2; spacing: 10
                    Repeater {
                        model: page.here
                        KeyCard {
                            required property var modelData
                            width: (flick.width - 10 - (flick.interactive ? 14 : 0)) / 2
                            height: Math.max(58, Math.min(96, (flick.height - 40) / 5))
                            what: modelData
                            onSent: page.toggle(modelData.id)
                        }
                    }
                }
                Line { visible: page.here.length === 0; x: 30; y: (flick.height - height) / 2; width: flick.width - 60; horizontalAlignment: Text.AlignHCenter; soft: true; text: qsTr("None yet. Every password stays home.") }
                WheelHandler {
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    enabled: flick.interactive
                    onWheel: (e) => flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - (e.pixelDelta.y || e.angleDelta.y / 2)))
                }
                ScrollBar { flickable: flick; visible: flick.interactive; anchors.right: parent.right; height: flick.height; y: flick.contentY }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                PushButton { height: 32; icon: TravelLook.icons.plus; text: qsTr("Bring another…"); enabled: page.plan.keysHome > 0; property string command: "bringAnother"; onClicked: page.win.run(command) }
                Line { Layout.fillWidth: true; opacity: page.here.length > 0 ? 1 : 0; size: 12; soft: true; text: qsTr("Tickets, hotels and cards you used lately are here already.") }
            }
        }
        ColumnLayout {
            Layout.preferredWidth: 330; Layout.maximumWidth: 330; Layout.fillHeight: true
            spacing: 14
            KeyRing { Layout.fillWidth: true; Layout.fillHeight: true; count: page.plan.keysHere; text: qsTr("come along", "passwords, under their number") }
            KeyRing { Layout.fillWidth: true; Layout.fillHeight: true; big: true; count: page.plan.keysHome; text: qsTr("stay home", "passwords, under their number") }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: Math.max(mailIcon.height, mailWords.implicitHeight) + 24
                radius: VirusLook.cardR; color: TravelLook.warnSoft; border.width: 1; border.color: TravelLook.warnLine
                opacity: page.mailHere ? 1 : 0.75
                PathIcon { id: mailIcon; x: 14; y: 12; size: 18; lineWidth: 2; path: TravelLook.icons.mail; color: VirusLook.warnInk }
                Text {
                    id: mailWords
                    x: 43; y: 12; width: parent.width - 57
                    textFormat: Text.StyledText; wrapMode: Text.Wrap; lineHeight: 1.2
                    text: "<b>" + qsTr("Your mail opens other doors.") + "</b> " + qsTr("Whoever reads it can ask sites for a new password. Bring it only if you need it.")
                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }
    KeyPicker { id: picker; parent: page; anchors.fill: parent; plan: page.plan; onPicked: (id) => page.toggle(id) }
}
