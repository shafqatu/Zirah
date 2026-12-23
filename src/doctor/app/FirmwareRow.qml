import QtQuick
import Zirah.Ui
import Zirah.Doctor

// A part's firmware on the repair shop's pages (board LendDesktop: "Touchpad
// firmware 1.4 → 1.6 · From the maker, through Zirah · can’t be undone ·
// Update"). Update asks first: firmware can't be undone.
Item {
    id: row
    property var p: ({})
    property bool detailed: false
    readonly property var up: p.update || null
    readonly property var job: ShopFirmware.job
    readonly property bool mine: (job.id || "") === (p.id || "") && (p.id || "") !== ""
    readonly property bool going: mine && job.done !== true
    readonly property bool failed: mine && job.done === true && (job.error || "") !== ""
    readonly property bool updated: p.state === "done" || (mine && job.done === true && (job.error || "") === "" && job.kind === "install")
    // fwupd's "System firmware" is "System" here: the line says "firmware" itself
    readonly property string part: (p.name || "").replace(/\s*firmware$/i, "") || (p.name || "")
    width: parent ? parent.width : 0
    height: Math.max(32, words.height)
    Accessible.role: Accessible.ListItem
    Accessible.name: title.text + ". " + sub.text

    function ask() {
        confirmDialog.ask(qsTr("Update the firmware of %1?").arg(row.p.name),
                          qsTr("From %1 to %2. Firmware can’t be undone, and %3 sees this update afterwards. Keep the computer on mains power until it’s done.")
                              .arg(row.p.version).arg(row.up.version).arg(Shop.ownerFirst),
                          qsTr("Update"), () => ShopFirmware.update(row.p.id), { danger: false })
    }

    Item {
        id: art
        width: row.detailed ? 36 : 28; height: width
        anchors.top: parent.top; anchors.topMargin: row.detailed ? 0 : 2
        FxIcon { id: fx; anchors.fill: parent; size: parent.width; iconId: "hardware" }
        AreaIcon { visible: !fx.available; anchors.fill: parent; size: parent.width; area: "firmware" }
    }
    Column {
        id: words
        x: art.width + 10
        width: parent.width - x - rightSide.width - 12
        spacing: 2
        Text {
            id: title
            width: parent.width
            text: row.up && !row.updated ? qsTr("%1 firmware %2 → %3").arg(row.part).arg(row.p.version).arg(row.up.version)
                                         : qsTr("%1 firmware %2").arg(row.part).arg(row.updated && row.job.to ? row.job.to : row.p.version)
            wrapMode: Text.Wrap
            color: DoctorLook.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(row.detailed ? 14 : 13); font.weight: Font.DemiBold
        }
        Text {
            id: sub
            width: parent.width
            text: row.up ? qsTr("From the maker, through Zirah · can’t be undone") : (row.p.vendor || "")
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            visible: row.detailed && !!row.up && text !== ""
            width: parent.width
            text: row.up ? row.up.summary || "" : ""
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            visible: !!row.up && row.p.live === false && !row.updated
            width: parent.width
            text: qsTr("It goes in at a restart, which only %1 can do.").arg(Shop.ownerFirst)
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            visible: row.failed
            width: parent.width
            text: row.job.error || ""
            wrapMode: Text.Wrap
            color: DoctorLook.tone("warn").ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        BarTrack {
            visible: row.going
            width: parent.width
            thickness: 6
            value: (row.job.percent || 0) / 100
        }
    }
    Item {
        id: rightSide
        anchors.right: parent.right
        anchors.top: parent.top; anchors.topMargin: 2
        width: Math.max(pill.visible ? pill.width : 0, updateButton.visible ? updateButton.width : 0)
        height: 28
        ShopPill {
            id: pill
            visible: !updateButton.visible
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            tone: row.failed ? "warn" : row.going ? "info" : !row.up || row.updated ? "ok" : "none"
            text: row.going ? (row.job.kind === "download" ? qsTr("Downloading… %1%").arg(row.job.percent || 0) : qsTr("Updating… %1%").arg(row.job.percent || 0))
                : row.failed ? qsTr("Didn’t update")
                : row.updated ? qsTr("Updated")
                : !row.up ? qsTr("Up to date")
                : qsTr("At a restart")
        }
        PushButton {
            id: updateButton
            visible: !!row.up && row.p.live !== false && !row.going && !row.updated
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            height: 28; fontSize: 12; padding: 12
            enabled: Shop.firmware && (ShopFirmware.job.done === true || ShopFirmware.job.kind === undefined)
            text: row.failed ? qsTr("Try again") : qsTr("Update")
            onClicked: row.ask()
        }
    }
}
