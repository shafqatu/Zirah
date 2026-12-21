import QtQuick
import Zirah.Ui
import Zirah.Installer

// Zirah Store has the same app: its walled copy first (a checked
// publisher, updates by itself, no password), and the file can still go
// into the box.
FocusScope {
    id: view
    required property var info
    property var store: ({})
    property var box: ({})
    signal boxRequested()
    signal storeRequested()
    signal closeRequested()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string name: info.name || ""
    // A Windows program: the right card is the program itself, in a C: drive of its own
    readonly property bool windows: info.kind === "windows"
    readonly property var sig: (info.windows || {}).signed || ({})
    readonly property string otherWay: windows ? qsTr("Use the Windows program") : qsTr("Install this file in the %1").arg(view.box.title || qsTr("Debian apps box"))
    implicitHeight: col.implicitHeight + 20 + 18
    focus: true
    Keys.onEscapePressed: view.closeRequested()
    Keys.onReturnPressed: view.storeRequested()
    Keys.onEnterPressed: view.storeRequested()

    Column {
        id: col
        x: 22; y: 20
        width: parent.width - 44
        spacing: 14

        Row {
            width: parent.width
            spacing: 12
            Item {
                width: 44; height: 44
                FxIcon { id: storeIcon; anchors.fill: parent; size: 44; iconId: "software" }
                PackageIcon { visible: !storeIcon.available; anchors.fill: parent; size: 44; source: view.store.icon || view.info.icon || "" }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 56
                spacing: 2
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Zirah Store has %1, walled").arg(view.store.name || view.name)
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: [qsTr("You opened %1 from a website").arg(view.name + (view.info.version ? " " + view.info.version : "")), view.info.sizeText || ""]
                          .filter(s => s !== "").join(" · ")
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        OriginLine {}

        Row {
            id: cards
            width: parent.width
            spacing: 10
            readonly property real cardH: Math.max(storeCol.implicitHeight, boxCol.implicitHeight) + 26
            // The store's copy
            Rectangle {
                width: (parent.width - 10) / 2; height: cards.cardH
                radius: view.c.square ? 0 : 10
                color: Look.accentSoft
                border.width: 1.5; border.color: Look.ring
                Column {
                    id: storeCol
                    x: 12; y: 12
                    width: parent.width - 24
                    spacing: 7
                    Row {
                        spacing: 8
                        Rectangle {
                            width: 26; height: 26; radius: view.c.square ? 0 : 7
                            color: Look.mono ? Look.paper : Look.alpha(Look.accent, 0.14)
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; path: Look.icons.shield; color: Look.accent }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            Text { text: qsTr("Get it from Zirah Store"); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { text: qsTr("Walled · recommended"); color: Look.ok; font.family: view.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        }
                    }
                    TickRow { text: view.store.developer ? qsTr("Checked publisher: %1").arg(view.store.developer) : qsTr("Checked publisher") }
                    TickRow { text: qsTr("Sees only the files you pick") }
                    TickRow { text: qsTr("Updates by itself") }
                    TickRow { text: qsTr("No password, for every account") }
                }
            }
            // The file, into the box
            Rectangle {
                width: (parent.width - 10) / 2; height: cards.cardH
                radius: view.c.square ? 0 : 10
                color: view.c.card
                border.width: 1; border.color: view.c.cardBorder
                Column {
                    id: boxCol
                    x: 12; y: 12
                    width: parent.width - 24
                    spacing: 7
                    Row {
                        width: parent.width
                        spacing: 8
                        BoxTag { visible: !view.windows; size: 26; letter: view.box.letter || "D"; hue: view.box.hue || "#BE123C" }
                        PackageIcon { visible: view.windows; width: 26; height: 26; size: 26; source: view.info.icon || "" }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 34
                            Text { width: parent.width; wrapMode: Text.Wrap; text: view.otherWay; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { text: qsTr("Administrator’s password"); color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
                        }
                    }
                    TickRow {
                        visible: !view.windows || view.sig.state !== "good"
                        path: Look.icons.warn; ink: Look.amber.ink
                        text: view.windows && view.sig.state === "unknown" ? qsTr("Signed, but Zirah can’t check it here") : qsTr("Zirah can’t check who made this file")
                    }
                    TickRow { visible: view.windows && view.sig.state === "good"; ink: view.c.muted; text: qsTr("Signed by %1").arg(view.sig.signer || "") }
                    TickRow { visible: view.windows; path: Look.icons.window; ink: view.c.muted; text: qsTr("In a C: drive of its own") }
                    TickRow { path: Look.icons.folder; ink: view.c.muted; text: qsTr("Sees your visible folders") }
                    TickRow { visible: !view.windows; path: Look.icons.refresh; ink: view.c.muted; text: qsTr("Updates inside the box") }
                    TickRow { visible: view.windows; path: Look.icons.refresh; ink: view.c.muted; text: qsTr("Updates only by itself, if it can") }
                    TickRow { path: Look.icons.info; ink: view.c.muted; text: Installer.userName ? qsTr("Only for you (%1)").arg(Installer.userName) : qsTr("Only for you") }
                }
            }
        }

        Text {
            visible: Installer.error !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: Installer.error
            color: view.c.bad
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }

        Item {
            width: parent.width; height: 30
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton { text: view.otherWay; onClicked: view.boxRequested() }
                PushButton { text: qsTr("Get it there"); primary: true; onClicked: view.storeRequested() }
            }
        }
    }
}
