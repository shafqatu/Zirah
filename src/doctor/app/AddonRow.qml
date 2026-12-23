import QtQuick
import Zirah.Ui
import Zirah.Doctor

// A Zirah-signed driver add-on on the repair shop's pages (board LendDesktop:
// "NVIDIA graphics add-on · Signed by Zirah · Sam keeps it or not · Installed").
// Install asks zirah-lendd (ShopDrivers.install); the owner decides afterwards.
Item {
    id: row
    property var a: ({})
    property bool detailed: false
    readonly property string state_: a.state || "none"
    readonly property bool asking: ShopDrivers.pending === (a.name || "")
    width: parent ? parent.width : 0
    height: Math.max(32, words.height)
    Accessible.role: Accessible.ListItem
    Accessible.name: (a.title || "") + ". " + sub.text

    Item {
        id: art
        width: row.detailed ? 36 : 28; height: width
        anchors.top: parent.top; anchors.topMargin: row.detailed ? 0 : 2
        FxIcon { id: fx; anchors.fill: parent; size: parent.width; iconId: row.a.icon || "drivers" }
        AreaIcon { visible: !fx.available; anchors.fill: parent; size: parent.width; area: "drivers" }
    }
    Column {
        id: words
        x: art.width + 10
        width: parent.width - x - rightSide.width - 12
        spacing: 2
        Text {
            width: parent.width
            text: row.a.title || ""
            wrapMode: Text.Wrap
            color: DoctorLook.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(row.detailed ? 14 : 13); font.weight: Font.DemiBold
        }
        Text {
            id: sub
            width: parent.width
            text: qsTr("Signed by Zirah · %1 keeps it or not").arg(Shop.ownerFirst)
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            visible: row.detailed && text !== ""
            width: parent.width
            text: [(row.a.device || "") !== "" ? qsTr("For the %1 in this computer").arg(row.a.device) : "", row.a.variant || ""].filter((s) => s !== "").join(" · ")
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            // Add-ons join at a start, and the shop can't restart a lent computer
            readonly property bool waits: row.state_ === "ready" || row.state_ === "waiting" || row.state_ === "installing" || (row.a.installed === true && row.a.merged !== true)
            visible: waits || (row.state_ === "bad" && (row.a.why || "") !== "")
            width: parent.width
            text: row.state_ === "bad" ? (row.a.why || "") : qsTr("Comes in when %1 next starts the computer").arg(Shop.ownerFirst)
            wrapMode: Text.Wrap
            color: row.state_ === "bad" ? DoctorLook.tone("warn").ink : DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
    Item {
        id: rightSide
        anchors.right: parent.right
        anchors.top: parent.top; anchors.topMargin: 2
        width: Math.max(pill.visible ? pill.width : 0, installButton.visible ? installButton.width : 0)
        height: 28
        ShopPill {
            id: pill
            visible: row.state_ !== "none"
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            tone: row.state_ === "bad" ? "warn" : row.state_ === "installing" ? "info" : "ok"
            text: row.state_ === "bad" ? qsTr("Didn’t load")
                : row.state_ === "installing" ? qsTr("Installing… %1%").arg(row.a.progress || 0)
                : qsTr("Installed")
        }
        PushButton {
            id: installButton
            visible: row.state_ === "none"
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            height: 28; fontSize: 12; padding: 12
            enabled: ShopDrivers.pending === "" && Shop.addons
            text: row.asking ? qsTr("Asking…") : qsTr("Install")
            onClicked: ShopDrivers.install(row.a.name)
        }
    }
}
