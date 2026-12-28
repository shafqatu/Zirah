import QtQuick
import Zirah.Ui
import Zirah.Store

// Store › Games, above the games (the Gaming board, steps 1 and 9): Steam by
// one click with the administrator's password once (G1), or on an ARM chip
// what Valve doesn't offer yet (G10); then the other places games live:
// Heroic and Lutris (checked apps) and play in the cloud as web apps.
Column {
    id: hero
    signal getSteam()   // the sheet first (GetSteamSheet.qml)
    readonly property var t: Theme.t
    readonly property var g: Store.revision < 0 || !Store.jobs ? ({}) : Store.games()
    readonly property bool arm: g.chip === "aarch64" && !g.steamHere
    readonly property var deep: Look.deepOf(arm ? "#B45309" : "#334155")
    spacing: 14

    Rectangle {
        id: steamCard
        width: parent.width
        height: steamRow.implicitHeight + 32
        radius: Look.heroR
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: hero.deep.a }
            GradientStop { position: 1; color: hero.deep.b }
        }
        border.width: Look.mono ? 1 : 0; border.color: hero.deep.border

        Row {
            id: steamRow
            x: 22; y: 16
            width: parent.width - 44
            spacing: 20
            Rectangle {
                width: 72; height: 72
                anchors.verticalCenter: parent.verticalCenter
                radius: Look.square ? 0 : 16
                color: Look.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.14)
                border.width: 1; border.color: Look.mono ? hero.deep.text : Qt.rgba(1, 1, 1, 0.3)
                PathIcon { anchors.centerIn: parent; path: hero.arm ? Look.icons.chip : Look.icons.gamepad; size: 38; lineWidth: 2; color: hero.deep.text }
            }
            Column {
                width: parent.width - 92 - (art.visible ? art.width + 20 : 0)
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Flow {
                    width: parent.width
                    spacing: 8
                    Text {
                        text: hero.arm ? qsTr("Steam isn’t made for ARM computers yet") : qsTr("Steam")
                        color: hero.deep.text; font.family: hero.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold
                    }
                    Repeater {
                        model: hero.arm ? [] : [qsTr("Proprietary"), qsTr("Made by Flathub’s volunteers")]
                        Rectangle {
                            required property string modelData
                            height: 22; width: chipText.implicitWidth + 16
                            radius: Look.pillR
                            color: Look.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.16)
                            border.width: Look.mono ? 1 : 0; border.color: hero.deep.text
                            Text { id: chipText; anchors.centerIn: parent; text: parent.modelData; color: hero.deep.text; font.family: hero.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: hero.arm ? qsTr("Valve has made Steam for ARM for its own headset, but doesn’t offer it for other computers yet. The day it does, Get Steam works here, with one click as on Intel and AMD. Until then, Heroic and games made for Linux play.")
                          : hero.g.installed ? qsTr("Steam is here. Windows games play through Proton, Steam’s own Windows layer; a game that can’t play on Linux says so as it starts.")
                          : qsTr("Your Steam games on Zirah. Windows games too, through Proton, Steam’s own Windows layer. One click; your administrator’s password once.")
                    color: hero.deep.muted; font.family: hero.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15
                }
                // (on ARM no button: there's nothing to get yet, and the text says
                // so; the day Flathub has an ARM Steam, Get Steam shows)
                Row {
                    visible: !hero.arm
                    spacing: 12
                    topPadding: 4
                    Rectangle {
                        id: steamButton
                        height: 32; width: steamLabel.implicitWidth + (lockIcon.visible ? 52 : 32)
                        radius: Look.square ? 0 : 7
                        color: Look.mono ? "#FFFFFF" : (steamMouse.pressed ? Qt.rgba(1, 1, 1, 0.8) : "#FFFFFF")
                        border.width: Look.mono ? 1 : 0; border.color: "#000000"
                        opacity: hero.g.lent ? 0.55 : 1
                        Row {
                            anchors.centerIn: parent
                            spacing: 6
                            PathIcon { id: lockIcon; visible: !hero.g.installed && !hero.g.busy; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.lock; size: 14; lineWidth: 2.2; color: Look.mono ? "#000000" : hero.deep.a }
                            Text {
                                id: steamLabel
                                anchors.verticalCenter: parent.verticalCenter
                                text: hero.g.busy ? qsTr("Installing · %1%").arg(hero.g.progress || 0) : hero.g.installed ? qsTr("Open Steam") : qsTr("Get Steam")
                                color: Look.mono ? "#000000" : hero.deep.a; font.family: hero.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                        }
                        MouseArea {
                            id: steamMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            enabled: !hero.g.busy && !hero.g.lent
                            onClicked: hero.g.installed ? Store.getSteam() : hero.getSteam()
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: steamLabel.text
                        HoverTip { target: steamButton; hovered: steamMouse.containsMouse; text: hero.g.lent ? qsTr("Not while this computer is lent") : (hero.g.installed ? "" : qsTr("Asks for the administrator’s password once")) }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: hero.g.installed ? qsTr("Updates come with your other apps") : qsTr("About 1.1 GB with what it needs · Intel and AMD computers")
                        color: hero.deep.muted; font.family: hero.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
            // Three made-up covers (nobody's art), as drawn
            Item {
                id: art
                visible: !hero.arm && hero.width > 760
                width: 200; height: 124
                anchors.verticalCenter: parent.verticalCenter
                Repeater {
                    model: [{ x: 0, y: 14, r: -7, h: "#B45309" }, { x: 112, y: 14, r: 7, h: "#0F766E" }, { x: 56, y: 0, r: 0, h: "#6D28D9" }]
                    Rectangle {
                        required property var modelData
                        required property int index
                        x: modelData.x; y: modelData.y; rotation: modelData.r
                        width: index === 2 ? 88 : 78; height: index === 2 ? 118 : 104
                        radius: Look.square ? 0 : 8
                        color: Look.mono ? "#FFFFFF" : modelData.h
                        border.width: 2; border.color: Look.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.5)
                        PathIcon {
                            anchors.centerIn: parent
                            path: [Look.icons.star, Look.icons.globe, Look.icons.gamepad][index]
                            size: 30; lineWidth: 2; color: Look.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.85)
                        }
                    }
                }
            }
        }
    }

    Text {
        text: qsTr("MORE PLACES YOUR GAMES LIVE")
        color: Theme.c.muted; font.family: hero.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
    }

    Row {
        id: places
        width: parent.width
        spacing: 12
        readonly property real cardW: (width - spacing * 2) / 3
        Repeater {
            model: [
                { id: "com.heroicgameslauncher.hgl", name: qsTr("Heroic"), what: qsTr("Epic, GOG and Amazon games"), icon: "gamepad", hue: "#0E7490",
                  chips: [qsTr("Checked publisher"), qsTr("Free"), qsTr("Intel, AMD and ARM")], button: qsTr("See it") },
                { id: "net.lutris.Lutris", name: qsTr("Lutris"), what: qsTr("Many stores, old favourites"), icon: "layers", hue: "#C2410C",
                  chips: [qsTr("Checked publisher"), qsTr("Free"), qsTr("Intel and AMD")], button: qsTr("See it"), x86: true },
                { id: "", name: qsTr("Play in the cloud"), what: qsTr("Cloud game services in a window of their own"), icon: "globe", hue: "#7C3AED",
                  chips: [qsTr("Needs fast internet"), qsTr("Their own accounts")], button: qsTr("Make a web app") }
            ]
            Rectangle {
                id: place
                required property var modelData
                readonly property var wash: Look.heroOf(modelData.hue)
                readonly property bool notHere: !!modelData.x86 && Store.games().chip === "aarch64"
                width: places.cardW; height: 148
                radius: Look.ir
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                opacity: notHere ? 0.6 : 1
                Column {
                    x: 14; y: 14
                    width: parent.width - 28
                    spacing: 8
                    Row {
                        spacing: 10
                        Rectangle {
                            width: 40; height: 40
                            radius: Look.square ? 0 : 10
                            color: Look.mono ? "transparent" : place.wash.a
                            border.width: 1; border.color: Look.mono ? Look.ink : place.wash.border
                            PathIcon { anchors.centerIn: parent; path: Look.icons[place.modelData.icon]; size: 21; lineWidth: 2; color: Look.mono ? Look.ink : place.wash.ink }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 1
                            Text { text: place.modelData.name; color: Theme.c.text; font.family: hero.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                            Text { width: place.width - 92; elide: Text.ElideRight; text: place.notHere ? qsTr("Not made for this computer’s chip") : place.modelData.what; color: Theme.c.muted; font.family: hero.t.font; font.pixelSize: Theme.fs(12) }
                        }
                    }
                    Flow {
                        width: parent.width
                        spacing: 5
                        Repeater {
                            model: place.modelData.chips
                            Rectangle {
                                required property string modelData
                                required property int index
                                height: 20; width: placeChip.implicitWidth + 14
                                radius: Look.pillR
                                readonly property var tone: Look.tone(index === 0 && place.modelData.id !== "" ? "ok" : "none")
                                color: Look.mono ? "transparent" : Look.rgba(tone.base, Look.dark ? 0.2 : 0.12)
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                Text { id: placeChip; anchors.centerIn: parent; text: parent.modelData; color: parent.tone.ink; font.family: hero.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                            }
                        }
                    }
                }
                PushButton {
                    x: 14; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                    text: place.modelData.button
                    enabled: !place.notHere
                    onClicked: {
                        if (place.modelData.id !== "") win.openApp(place.modelData.id)
                        else Store.startProgram("zirah-control-panel", ["--page", "webapps"])
                    }
                }
            }
        }
    }

    Text {
        text: qsTr("MADE FOR LINUX, FROM CHECKED MAKERS")
        color: Theme.c.muted; font.family: hero.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
    }
}
