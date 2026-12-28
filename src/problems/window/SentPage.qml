import QtQuick
import QtQuick.Layouts
import Zirah.Ui
import Zirah.App

// Sent (the board "Sent"): its number, where it went, and what comes next.
PageBody {
    id: page
    link: qsTr("See it in Control Panel › Privacy")
    onLinkClicked: Problems.openPrivacySettings()
    buttons: [ PushButton { text: qsTr("Done"); primary: true; onClicked: Problems.close() } ]

    Hero {
        Layout.fillWidth: true
        hue: Look.green
        icon: Look.icons.check
        title: qsTr("Sent. Thank you.")
        sub: qsTr("Report %1 · %2").arg(Problems.result.number || "").arg(Problems.result.when || "")
        // A check with the second tick: its row waits for a look before it goes on the list
        more: Problems.kind === "check" && Problems.check.list === true
              ? qsTr("It went to %1. Its row goes on the list at zirah.org once we’ve looked at it. Keep this number: the row stays until it’s removed with it.").arg(Problems.host)
              : qsTr("It went to %1. No answer comes by mail: Zirah doesn’t know who you are.").arg(Problems.host)
        move: "happy"
        moveText: qsTr("The professor is glad.")
    }

    // Sent, read, fixed
    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Repeater {
            model: [{ t: qsTr("Sent"), s: Problems.result.when || "", done: true },
                    { t: qsTr("Read"), s: qsTr("When someone has read it"), done: false },
                    { t: qsTr("Fixed in an update"), s: qsTr("The update’s notes say so too"), done: false }]
            delegate: PlainCard {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                implicitHeight: 76
                Rectangle { x: 14; y: 14; width: parent.width - 28; height: 4; radius: 2; color: modelData.done ? Look.okInk : Look.track }
                Rectangle {
                    x: 14; y: 30; width: 26; height: 26; radius: Look.square ? 0 : 13
                    color: modelData.done ? Look.okSoft : Look.noneSoft
                    border.width: 1; border.color: modelData.done ? Look.okInk : Look.ringOff
                    PathIcon { anchors.centerIn: parent; visible: modelData.done; size: 14; lineWidth: 2.2; path: Look.icons.check; color: Look.okInk }
                    Text { anchors.centerIn: parent; visible: !modelData.done; text: index + 1; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
                TwoLines { x: 50; y: 28; width: parent.width - 64; title: modelData.t; text: modelData.s; titleSize: 13.5; textSize: 12 }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Repeater {
            model: [{ i: Look.icons.lock, h: Look.amber, t: qsTr("Your delete key stays here"), s: qsTr("With it you can ask for the report to be deleted before the 90 days.") },
                    { i: Look.icons.refresh, h: Look.blue, t: qsTr("You’ll see when it’s fixed"), s: qsTr("Once a day Zirah asks about its own reports, by their number only.") }]
            delegate: PlainCard {
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: Math.max(70, fact.implicitHeight + 28)
                IconBox { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 36; hue: modelData.h; path: modelData.i }
                TwoLines { id: fact; x: 62; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 76; title: modelData.t; text: modelData.s }
            }
        }
    }
    Item { Layout.fillHeight: true }
}
