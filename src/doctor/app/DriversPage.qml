import QtQuick
import Zirah.Ui
import Zirah.Doctor

// Drivers (the repair shop's, board LendDesktop): Zirah-signed driver add-ons
// that fit this computer's parts, as Control Panel › Drivers offers them.
// Install asks zirah-lendd, which puts it in the update service's own way;
// the owner keeps it or removes it afterwards, and sees it in the note.
DocPage {
    id: page
    title: qsTr("Drivers")
    text: qsTr("Driver add-ons signed by Zirah that fit this computer’s parts. One put in now comes in when %1 next starts the computer, and %1 keeps it or removes it.").arg(Shop.ownerFirst)
    move: "reads"
    tools: [
        PushButton {
            text: qsTr("Look again")
            icon: DoctorLook.icons.refresh
            onClicked: ShopDrivers.refresh()
        }
    ]
    readonly property real contentWidth: Math.min(page.innerWidth, 1000)
    Component.onCompleted: ShopDrivers.refresh()

    DocCard {
        width: page.contentWidth
        spacing: 16
        Repeater {
            model: ShopDrivers.list
            delegate: AddonRow {
                required property var modelData
                a: modelData
                detailed: true
            }
        }
        Text {
            visible: ShopDrivers.list.length === 0
            width: parent.width
            text: ShopDrivers.loaded ? qsTr("No driver add-on fits this computer’s parts: what it has works with the drivers Zirah comes with.") : qsTr("Looking…")
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
    }
    Text {
        visible: ShopDrivers.error !== ""
        width: page.contentWidth
        text: ShopDrivers.error
        wrapMode: Text.Wrap
        color: DoctorLook.tone("warn").ink
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
    }
    Text {
        width: page.contentWidth
        text: qsTr("Only add-ons Zirah signed can go in. A driver from elsewhere can’t, and nothing changes in %1’s own files.").arg(Shop.ownerFirst)
        wrapMode: Text.Wrap
        color: DoctorLook.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
}
