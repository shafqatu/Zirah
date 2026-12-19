import QtQuick
import Ferrix.Ui
import Ferrix.Lockers

// QEMU isn't on this computer yet: it comes as a signed add-on to the
// system (docs/design.md, "System add-ons"), fetched the first time someone
// makes a virtual machine, with its size said first. An administrator's
// password, as for drivers.
Rectangle {
    id: card
    readonly property var a: Machines.addon
    readonly property string state: a.state || "none"
    readonly property bool arm: Machines.hostArch === "aarch64"
    // What the channel says; before it's asked, what Ferrix 0.x's add-on is
    readonly property real download: a.downloadSize > 0 ? a.downloadSize : (arm ? 21 : 25) * 1048576
    readonly property real onDisk: a.installedSize > 0 ? a.installedSize : (arm ? 502 : 126) * 1048576
    readonly property var hero: Look.heroOf("#0E7490")
    height: col.implicitHeight + 32
    radius: Look.heroR
    border.width: 1
    border.color: hero.border
    gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0; color: card.hero.a }
        GradientStop { position: 1; color: card.hero.b }
    }

    // The add-on as a piece joining the sealed system
    Item {
        id: art
        x: 20; y: 16
        width: 120; height: 84
        Rectangle {
            x: 0; y: 14; width: 78; height: 56
            radius: Look.square ? 0 : 6
            color: Look.mono ? Look.paper : Look.cardSolid
            border.width: 1; border.color: Look.mono ? Look.ink : card.hero.border
            Text { anchors.centerIn: parent; text: "/usr"; color: card.hero.ink; font.family: Theme.monoFont; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            PathIcon { x: 6; y: 6; path: Look.icons.lock; size: 12; lineWidth: 2; color: card.hero.ink }
        }
        Rectangle {
            x: 66; y: card.state === "on" ? 22 : 4; width: 50; height: 40
            Behavior on y { NumberAnimation { duration: Theme.durSlow; easing.type: Easing.OutCubic } }
            radius: Look.square ? 0 : 6
            color: Look.mono ? Look.ink : card.hero.mid
            border.width: Look.mono ? 1 : 0; border.color: Look.ink
            PathIcon { anchors.centerIn: parent; path: Look.icons.vm; size: 20; lineWidth: 2; color: Look.mono ? Look.paper : "#FFFFFF" }
        }
    }

    Column {
        id: col
        anchors.left: art.right; anchors.leftMargin: 18
        anchors.right: buttons.left; anchors.rightMargin: 16
        y: 16
        spacing: 5
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: card.a.service === false ? qsTr("QEMU isn’t on this copy of Ferrix")
                  : card.state === "installing" ? qsTr("Getting QEMU…")
                  : card.state === "ready" && card.a.live && !card.a.error ? qsTr("QEMU is joining the system…")
                  : card.state === "ready" ? qsTr("QEMU comes in at the next restart")
                  : qsTr("Virtual machines need QEMU, an add-on")
            color: card.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: card.a.service === false
                  ? qsTr("Add-ons come with installed Ferrix: this development copy has none. Developers can merge the vm add-on by hand (docs/design.md, “Virtual machines”).")
                  : card.state === "ready" && card.a.live && !card.a.error ? qsTr("Downloaded and checked: it’s signed by Ferrix.")
                  : card.state === "ready" ? qsTr("It’s downloaded and signed by Ferrix, but couldn’t join the system while it runs. Restart, then make your virtual machine.")
                  : qsTr("QEMU, its UEFI firmware and its helpers come as a signed add-on to the system, made by Ferrix for this version: %1 to download, %2 on disk. Nothing else changes, and Remove takes it away again.")
                        .arg(Machines.niceSize(card.download)).arg(Machines.niceSize(card.onDisk))
            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
        }
        // Progress while it downloads
        Rectangle {
            visible: card.state === "installing"
            width: parent.width; height: 8
            radius: Look.square ? 0 : 4
            color: Look.track
            Rectangle {
                width: parent.width * Math.max(0.03, (card.a.progress || 0) / 100); height: parent.height
                radius: parent.radius
                color: Look.mono ? Look.ink : card.hero.mid
            }
        }
        Text {
            visible: !!card.a.error
            width: parent.width; wrapMode: Text.Wrap
            text: card.a.error || ""
            color: Look.tone("bad").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Row {
        id: buttons
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        PushButton {
            visible: card.a.service !== false && (card.state === "none" || !!card.a.error)
            text: card.a.asking ? qsTr("Asking…") : qsTr("Get QEMU · %1").arg(Machines.niceSize(card.download))
            primary: true
            enabled: !card.a.asking
            onClicked: win.whenDownloading(qsTr("QEMU"), Machines.niceSize(card.download), () => Machines.getQemu())
        }
    }
}
