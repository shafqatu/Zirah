import QtQuick
import Zirah.Ui
import Zirah.Lockers

// While this computer is lent to a child, or lent without installing apps
// (src/lend): New Container, New Linux Box and New Virtual Machine say why
// there's nothing new. What's here already still opens.
// boxesOnly: lent with installing on, New Linux Box only (a lent account has
// no ids to spare for a box: lent.h); containers and VMs still can be made.
Item {
    id: page
    property string kind: "newBox"          // the page it stands for
    property bool boxesOnly: false
    readonly property color brass: "#B7791F"
    readonly property var hero: Look.heroOf(brass)

    PageHeader {
        id: head
        x: 18; y: 14; width: parent.width - 36
        title: page.kind === "newContainer" ? qsTr("New container") : page.kind === "newVm" ? qsTr("New virtual machine") : qsTr("New Linux box")
        sub: page.boxesOnly ? qsTr("New containers and virtual machines can still be made.") : qsTr("Nothing new while this computer is lent.")
    }

    Rectangle {
        id: card
        anchors.horizontalCenter: parent.horizontalCenter
        y: head.y + head.height + Math.max(24, (parent.height - head.height - height) / 3)
        width: Math.min(460, parent.width - 60)
        height: col.implicitHeight + 44
        radius: Look.heroR
        gradient: Gradient {
            GradientStop { position: 0; color: page.hero.a }
            GradientStop { position: 1; color: page.hero.b }
        }
        border.width: 1; border.color: page.hero.border
        Accessible.role: Accessible.StaticText
        Accessible.name: title.text + ". " + line.text

        Column {
            id: col
            x: 24; y: 22; width: parent.width - 48
            spacing: 10
            // A locker, and the lending's key on it
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 76; height: 64
                Rectangle {
                    x: 6; width: 58; height: 58
                    radius: Look.square ? 0 : 14
                    color: Look.mono ? Look.paper : page.hero.soft
                    border.width: Look.mono ? 1.5 : 0; border.color: Look.ink
                    PathIcon { anchors.centerIn: parent; size: 32; lineWidth: 1.8; path: Look.icons.cube; color: page.hero.ink; opacity: 0.6 }
                }
                Rectangle {
                    x: 46; y: 34; width: 30; height: 30
                    radius: Look.square ? 0 : 15
                    color: Look.mono ? Look.ink : page.hero.mid
                    border.width: 2; border.color: Look.mono ? Look.paper : Look.cardSolid
                    PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.3; color: Look.mono ? Look.paper : "#FFFFFF"
                               path: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01" }
                }
            }
            Text {
                id: title
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: page.boxesOnly ? qsTr("Not while this computer is lent") : qsTr("Installing isn’t part of this lending")
                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Text {
                id: line
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: page.boxesOnly ? qsTr("Linux boxes are made only in this computer’s own accounts, not in a lent one.")
                                     : qsTr("%1 lent this computer to %2 without new apps.").arg(Lend.ownerFirst).arg(Lend.name)
                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                visible: !page.boxesOnly
                text: qsTr("Everything already here still opens.")
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
}
