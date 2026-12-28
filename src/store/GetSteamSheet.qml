import QtQuick
import Zirah.Ui
import Zirah.Store

// Before Steam comes (the Gaming board, step 2): what comes with it, what it
// can reach and what it can't, who makes it, and that Steam asks its own
// terms itself (Zirah never agrees for anyone). Not now is the default.
Item {
    id: sheetHost
    visible: false
    readonly property var t: Theme.t
    function show() { visible = true; notNow.forceActiveFocus() }
    function close() { visible = false }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, Look.mono ? 0 : 0.32) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(760, parent.width - 40)
        height: col.implicitHeight + 40
        Keys.onEscapePressed: sheetHost.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text

        Column {
            id: col
            x: 24; y: 20
            width: parent.width - 48
            spacing: 14
            Row {
                spacing: 12
                Rectangle {
                    width: 44; height: 44
                    radius: Look.square ? 0 : 11
                    readonly property var wash: Look.heroOf("#334155")
                    color: Look.mono ? "transparent" : wash.a
                    border.width: 1; border.color: Look.mono ? Look.ink : wash.border
                    PathIcon { anchors.centerIn: parent; path: Look.icons.gamepad; size: 24; lineWidth: 2; color: Look.mono ? Look.ink : parent.wash.ink }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text { id: title; text: qsTr("Get Steam"); color: Theme.c.text; font.family: sheetHost.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold }
                    Text { text: qsTr("From Flathub · Proprietary · for everyone on this computer"); color: Theme.c.muted; font.family: sheetHost.t.font; font.pixelSize: Theme.fs(12.5) }
                }
            }

            Row {
                width: parent.width
                spacing: 22
                Column {
                    width: (parent.width - 23) / 2
                    spacing: 9
                    Text { text: qsTr("What comes"); color: Theme.c.text; font.family: sheetHost.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                    Repeater {
                        model: [
                            { hue: "#334155", icon: "gamepad", a: qsTr("Steam"), b: qsTr("Flathub’s copy, kept up to date by the Store") },
                            { hue: "#1D4ED8", icon: "apps", a: qsTr("What it runs on"), b: qsTr("Flathub’s base, with its 32-bit half for old games") },
                            { hue: "#15803D", icon: "chip", a: qsTr("Your graphics card’s piece"), b: qsTr("the matching driver part, when the NVIDIA add-on is on") },
                            { hue: "#6D28D9", icon: "window", a: qsTr("Steam’s own screen"), b: qsTr("X11 only for Steam and its games") }
                        ]
                        Row {
                            required property var modelData
                            spacing: 10
                            Rectangle {
                                width: 30; height: 30
                                radius: Look.square ? 0 : 8
                                readonly property var wash: Look.heroOf(parent.modelData.hue)
                                color: Look.mono ? "transparent" : wash.a
                                border.width: 1; border.color: Look.mono ? Look.ink : wash.border
                                PathIcon { anchors.centerIn: parent; path: Look.icons[parent.parent.modelData.icon]; size: 16; lineWidth: 2; color: Look.mono ? Look.ink : parent.wash.ink }
                            }
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                Text { text: parent.parent.modelData.a; color: Theme.c.text; font.family: sheetHost.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                Text { width: (col.width - 23) / 2 - 40; wrapMode: Text.Wrap; text: parent.parent.modelData.b; color: Theme.c.muted; font.family: sheetHost.t.font; font.pixelSize: Theme.fs(12) }
                            }
                        }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("About 1.1 GB in all. Steam fetches its own parts at its first start too.")
                        color: Theme.c.muted; font.family: sheetHost.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Rectangle { width: 1; height: walls.height; color: Look.line }
                Column {
                    id: walls
                    width: (parent.width - 23) / 2
                    spacing: 7
                    Text { text: qsTr("What Steam can reach"); color: Theme.c.text; font.family: sheetHost.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                    Repeater {
                        model: [
                            { yes: true, a: qsTr("The internet"), b: qsTr("to sign in, buy and download games") },
                            { yes: true, a: qsTr("Game controllers and other devices"), b: qsTr("all of them: that’s how it sees pads, wheels and headsets") },
                            { yes: true, a: qsTr("Bluetooth, USB drives and SD cards"), b: qsTr("for controllers, and game libraries on another drive") },
                            { yes: true, a: qsTr("Music and Pictures, to read"), b: qsTr("for soundtracks and screenshots") },
                            { yes: false, a: qsTr("Documents, Desktop, Downloads"), b: "" },
                            { yes: false, a: qsTr("Other apps’ windows and keys"), b: qsTr("its X screen is its own") },
                            { yes: false, a: qsTr("Your passwords and keyring"), b: "" }
                        ]
                        Row {
                            required property var modelData
                            spacing: 8
                            Rectangle {
                                width: 18; height: 18; radius: Look.square ? 0 : 9
                                y: 1
                                readonly property var tone: Look.tone(parent.modelData.yes ? "warn" : "ok")
                                color: Look.mono ? "transparent" : tone.soft
                                border.width: 1; border.color: Look.mono ? Look.ink : Look.rgba(tone.fill, 0.5)
                                PathIcon { anchors.centerIn: parent; path: parent.parent.modelData.yes ? Look.icons.open : Look.icons.lock; size: 10; lineWidth: 2.4; color: parent.tone.ink }
                            }
                            Column {
                                Text { text: parent.parent.modelData.a; color: Theme.c.text; font.family: sheetHost.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { visible: text !== ""; width: walls.width - 30; wrapMode: Text.Wrap; text: parent.parent.modelData.b; color: Theme.c.muted; font.family: sheetHost.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                        }
                    }
                }
            }

            Repeater {
                model: [
                    { tone: "warn", icon: "warn", text: qsTr("<b>Made by Flathub’s volunteers, not checked by Valve.</b> Zirah knows this one, so you don’t need to switch on all community apps for it: only your administrator’s password, once.") },
                    { tone: "none", icon: "pick", text: qsTr("Steam asks you to agree to its own terms the first time it opens. Zirah doesn’t agree for you.") }
                ]
                Rectangle {
                    required property var modelData
                    width: col.width; height: stripText.implicitHeight + 18
                    radius: Look.ir
                    readonly property var tone: Look.tone(modelData.tone)
                    color: Look.mono ? "transparent" : Look.rgba(tone.base, Look.dark ? 0.16 : 0.09)
                    border.width: 1; border.color: Look.mono ? Look.ink : Look.rgba(tone.base, 0.35)
                    PathIcon { x: 12; y: 10; path: Look.icons[parent.modelData.icon]; size: 16; lineWidth: 2.1; color: parent.tone.ink }
                    Text {
                        id: stripText
                        x: 38; y: 9; width: parent.width - 50; wrapMode: Text.Wrap; textFormat: Text.StyledText
                        text: parent.modelData.text
                        color: Theme.c.text; font.family: sheetHost.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            Item {
                width: parent.width; height: 34
                Row {
                    anchors.right: parent.right
                    spacing: 10
                    PushButton {
                        id: notNow
                        text: qsTr("Not now")
                        onClicked: sheetHost.close()
                    }
                    PushButton {
                        text: qsTr("Get Steam")
                        primary: true
                        onClicked: {
                            sheetHost.close()
                            win.whenDownloading(qsTr("Steam"), qsTr("about 1.1 GB"), () => Store.getSteam())
                        }
                    }
                }
            }
        }
    }
}
