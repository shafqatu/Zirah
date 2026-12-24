import QtQuick
import Zirah.Ui
import Zirah.Doctor

// Firmware (the repair shop's, board LendDesktop): the parts' makers' updates
// through fwupd. Update asks first, since firmware can't be undone; the owner
// sees each update afterwards. Parts whose firmware goes in at a restart wait
// for the owner: the shop can't restart a lent computer.
DocPage {
    id: page
    title: qsTr("Firmware")
    text: qsTr("Updates from the parts’ makers, through Zirah. Firmware can’t be undone, and %1 sees each update afterwards.").arg(Shop.ownerFirst)
    move: "reads"
    tools: [
        PushButton {
            text: ShopFirmware.job.kind === "look" && ShopFirmware.job.done !== true ? qsTr("Looking…") : qsTr("Look for updates")
            icon: DoctorLook.icons.refresh
            enabled: ShopFirmware.service && (ShopFirmware.job.kind === undefined || ShopFirmware.job.done === true)
            onClicked: ShopFirmware.look()
        }
    ]
    readonly property real contentWidth: Math.min(page.innerWidth, 1000)
    readonly property var withUpdate: ShopFirmware.parts.filter((p) => !!p.update || p.state === "done")
    readonly property var upToDate: ShopFirmware.parts.filter((p) => !p.update && p.state !== "done")
    Component.onCompleted: ShopFirmware.refresh()

    DocCard {
        visible: ShopFirmware.loaded && !ShopFirmware.service
        width: page.contentWidth
        tone: "info"
        Text {
            width: parent.width
            text: qsTr("fwupd, which brings the makers’ firmware, isn’t on this computer.")
            wrapMode: Text.Wrap
            color: DoctorLook.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
    }
    DocCard {
        id: problemCard
        readonly property string problem: ShopFirmware.job.kind === "look" && (ShopFirmware.job.error || "") !== "" ? ShopFirmware.job.error : ShopFirmware.listProblem
        visible: problem !== ""
        width: page.contentWidth
        tone: "warn"
        Text {
            width: parent.width
            text: problemCard.problem
            wrapMode: Text.Wrap
            color: DoctorLook.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }
    SectionHead {
        visible: ShopFirmware.service
        width: page.contentWidth
        text: qsTr("Updates")
        note: page.withUpdate.length > 0 ? qsTr("Keep the computer on mains power while one goes in") : ""
    }
    DocCard {
        visible: ShopFirmware.service
        width: page.contentWidth
        spacing: 16
        Repeater {
            model: page.withUpdate
            delegate: FirmwareRow {
                required property var modelData
                p: modelData
                detailed: true
            }
        }
        Text {
            visible: page.withUpdate.length === 0
            width: parent.width
            text: ShopFirmware.loaded ? qsTr("No firmware updates for this computer’s parts.") : qsTr("Looking…")
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
    }
    SectionHead {
        visible: page.upToDate.length > 0
        width: page.contentWidth
        text: qsTr("Up to date")
    }
    DocCard {
        visible: page.upToDate.length > 0
        width: page.contentWidth
        spacing: 12
        Repeater {
            model: page.upToDate
            delegate: FirmwareRow {
                required property var modelData
                p: modelData
            }
        }
    }
}
