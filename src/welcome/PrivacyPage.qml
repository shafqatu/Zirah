import QtQuick
import Zirah.Ui
import Zirah.Welcome

// Step 7, Privacy, as the board has it: what Zirah sends (nothing, said
// plainly, with the counts Control Panel › Privacy shows), the camera and
// the microphone (the same switches as Control Panel › Privacy), whether
// Zirah looks for firmware updates ("Once a day" picked; the same choice as
// Updates & Recovery's firmware card); and what's always on, for the camera,
// microphone and screen.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var h: host || ({})
    readonly property color amber: "#D97706"
    readonly property var hh: Look.hero(amber)

    component RowIcon: IconBox {
        property color hue: "#22C55E"
        width: 36; height: 36; iconSize: 18
        color: Look.mono ? Look.paper : Look.dk ? Look.alpha(hue, 0.2) : Look.hue(hue).soft
        ink: Look.hue(hue).ink
    }

    StepHeader {
        id: header
        width: parent.width
        eyebrow: page.host ? page.host.stepText("privacy") : ""
        title: qsTr("Your privacy")
        sub: qsTr("What leaves this computer, and what apps may know.")
    }

    Hero {
        id: hero
        y: header.height + 16
        width: parent.width
        height: 128
        hue: page.amber
        Rectangle {
            x: 20; anchors.verticalCenter: parent.verticalCenter
            width: 72; height: 72; radius: Look.square ? 0 : 36
            color: Look.mono ? Look.paper : Look.hue(page.amber).soft
            border.width: 1; border.color: Look.mono ? Look.ink : page.hh.line
            PathIcon {
                anchors.centerIn: parent
                size: 40; lineWidth: 1.8
                path: "M12 3l7 3v5c0 4.5-3 8.5-7 10c-4-1.5-7-5.5-7-10V6z M8 12s1.6-2.6 4-2.6 4 2.6 4 2.6-1.6 2.6-4 2.6S8 12 8 12z M12 11.4h.01"
                color: page.hh.ink
            }
        }
        Column {
            x: 110; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 3 * 96 - 22
            spacing: 4
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("Nothing about how you use this computer is sent to us")
                color: page.k.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                lineHeight: 1.2
                text: qsTr("No usage tracking and no ads. The only automatic connections are the checks for updates, and Security Center lists them.")
                color: page.k.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Repeater {
                model: [qsTr("usage reports sent"), qsTr("crash reports sent"), qsTr("advertising IDs kept")]
                delegate: Rectangle {
                    id: counter
                    required property string modelData
                    width: 88; height: 76
                    radius: page.k.ir
                    color: page.hh.chip
                    border.width: 1; border.color: page.hh.chipBorder
                    Column {
                        anchors.centerIn: parent
                        width: parent.width - 10
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: "0"; color: page.hh.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.Bold }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: counter.modelData
                               color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
            }
        }
    }

    // The three choices
    Tile {
        id: choices
        y: hero.y + hero.height + 14
        width: parent.width
        height: 210
        big: true
        // The camera
        Item {
            x: 16; y: 0
            width: parent.width - 32; height: 70
            RowIcon {
                anchors.verticalCenter: parent.verticalCenter
                hue: "#0EA5E9"
                path: "M4 7h3l2-2h6l2 2h3v12H4z M12 10a3 3 0 1 0 0 6a3 3 0 1 0 0-6z"
            }
            Column {
                x: 50; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 60
                spacing: 2
                Text { text: qsTr("Camera"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: page.h.camera !== false ? qsTr("Apps ask before they use it, and a light shows while one does.") : qsTr("Off: no app can use it, until you turn it on in Control Panel › Privacy.")
                       color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
            Toggle {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Camera")
                checked: page.h.camera !== false
                onToggled: (on) => page.host.camera = on
            }
        }
        Rectangle { x: 16; y: 70; width: parent.width - 32; height: 1; color: page.k.line }
        // The microphone
        Item {
            x: 16; y: 70
            width: parent.width - 32; height: 70
            RowIcon {
                anchors.verticalCenter: parent.verticalCenter
                hue: "#F97316"
                path: "M12 3a3 3 0 0 1 3 3v6a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M5 11a7 7 0 0 0 14 0 M12 18v3"
            }
            Column {
                x: 50; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 60
                spacing: 2
                Text { text: qsTr("Microphone"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: page.h.mic !== false ? qsTr("Apps ask before they listen, and a light shows while one does.") : qsTr("Off: apps hear silence, until you turn it on in Control Panel › Privacy.")
                       color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
            Toggle {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Microphone")
                checked: page.h.mic !== false
                onToggled: (on) => page.host.mic = on
            }
        }
        Rectangle { x: 16; y: 140; width: parent.width - 32; height: 1; color: page.k.line }
        // Firmware updates: the parts' makers' fixes, from the LVFS's public list
        Item {
            x: 16; y: 140
            width: parent.width - 32; height: 70
            RowIcon {
                anchors.verticalCenter: parent.verticalCenter
                hue: "#D97706"
                path: "M8 8h8v8H8z M5 5h14v14H5z M9 2v3 M15 2v3 M9 19v3 M15 19v3 M2 9h3 M2 15h3 M19 9h3 M19 15h3"
            }
            Column {
                x: 50; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - firmwareChoice.width - 16
                spacing: 2
                Text { text: qsTr("Firmware updates"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap
                       text: page.h.firmware === "never" ? qsTr("Off: Zirah never looks. You can turn it on in Control Panel › Updates & Recovery.")
                             : page.h.firmware === "manual" ? qsTr("Zirah looks at the makers’ public list only when you press Look now.")
                             : qsTr("Zirah fetches the makers’ public list (the LVFS); which parts you have is never sent.")
                       color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
            Segmented {
                id: firmwareChoice
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                options: [{ label: qsTr("Once a day"), value: "daily" }, { label: qsTr("When I ask"), value: "manual" }, { label: qsTr("Never"), value: "never" }]
                current: page.h.firmware || "daily"
                onPicked: (v) => page.host.firmware = v
                Accessible.name: qsTr("Look for firmware updates")
            }
        }
    }

    // Always on, whatever is chosen
    Text {
        id: alwaysTitle
        y: choices.y + choices.height + 16
        text: qsTr("Always on, at both levels")
        color: page.k.text
        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
    }
    Row {
        y: alwaysTitle.y + alwaysTitle.height + 8
        width: parent.width
        spacing: 10
        Repeater {
            model: [["#0EA5E9", "M3 7h12v10H3z M15 10l6-3v10l-6-3", qsTr("Camera"), qsTr("Apps ask first; a light shows while it’s on.")],
                    ["#F43F5E", "M12 3a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M5 11a7 7 0 0 0 14 0 M12 18v3", qsTr("Microphone"), qsTr("Apps ask first; a light shows while it listens.")],
                    ["#8B5CF6", "M3 4h18v12H3z M8 20h8 M12 16v4", qsTr("Your screen"), qsTr("Recording or sharing it asks, every time.")]]
            delegate: Tile {
                id: always
                required property var modelData
                width: (parent.width - 20) / 3; height: 62
                RowIcon {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    width: 32; height: 32; iconSize: 16
                    hue: always.modelData[0]
                    path: always.modelData[1]
                }
                Column {
                    x: 54; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 64
                    spacing: 1
                    Text { text: always.modelData[2]; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: always.modelData[3]
                           color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M12 3l7 3v5c0 4.5-3 8.5-7 10c-4-1.5-7-5.5-7-10V6z"
        text: qsTr("More in Control Panel › Privacy: which apps used what, and when.")
        Btn { text: qsTr("Back"); onClicked: page.host.back() }
        Btn { text: qsTr("Continue"); kind: "primary"; pad: 26; onClicked: page.host.next() }
    }
}
