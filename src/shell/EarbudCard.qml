import QtQuick
import Zirah.Ui
import Zirah.Shell

// One of the earbuds' cards (EarbudCards, earbudcards.h), top right with the
// others (canvas board AirPodsDesktop):
//   case       the case was opened close by: batteries, Connect, and from now on by themselves?
//   line       they connected by themselves: one line, gone after four seconds
//   out        a bud came out and the music paused
//   low        a battery is at 10%, once per charge
//   elsewhere  they play on another device: how to have them here (Zirah never takes them:
//              no part in Apple's own switching, the legal check of 21 Dec 2026)
//   silent     they didn't answer
//   mic        their own microphone channel didn't start; headset mode took over
//   nocase     this computer's Bluetooth can't see a case open
// The surface never takes the keyboard, so typing elsewhere answers nothing.
Rectangle {
    id: card
    property var item: ({})
    readonly property var t: Theme.t
    readonly property string kind: item.kind || ""
    readonly property var pr: item.pair || ({})
    readonly property bool apple: pr.brand === "apple"
    readonly property string shape: pr.shape || "stem"
    readonly property bool classic: t.popRadius === 0
    readonly property string host: item.host || qsTr("another device")
    function act(what, yes) { EarbudCards.act(card.item.id, what, yes === true) }
    radius: t.popRadius
    color: t.popSolid
    border.width: 1
    border.color: t.popBorder
    height: body.implicitHeight + 28
    Accessible.role: Accessible.AlertMessage
    Accessible.name: kind === "case" ? qsTr("%1, right here, with the case open").arg(pr.name) : kind === "line" ? lineTitle.text : kind === "low" ? lowTitle.text : kind === "out" ? qsTr("Paused: a bud came out") : offTitle.text

    Timer { running: card.kind === "line"; interval: 4000; onTriggered: card.act("gone") }

    component Words: Text {
        color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); wrapMode: Text.Wrap; textFormat: Text.PlainText
    }
    component Close: PathIcon {
        id: closeIcon
        size: 11; lineWidth: 2.4; color: card.t.muted; path: "M6 6l12 12 M18 6L6 18"
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Close")
        MouseArea { id: closeMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: card.act("gone") }
        HoverTip { target: closeIcon; hovered: closeMouse.containsMouse; text: qsTr("Close") }
    }

    Column {
        id: body
        x: 14; y: 14
        width: parent.width - 28
        spacing: 12

        // ---- The case is open ----
        PageHero {
            visible: card.kind === "case"
            width: parent.width; height: 176; padding: 0
            hue: "#4F46E5"
            Item { width: body.width; height: 176
                   EarbudCase { anchors.centerIn: parent; tall: 152; opened: true; shape: card.shape } }
        }
        Column {
            visible: card.kind === "case"
            width: parent.width; spacing: 2
            Words { width: parent.width; text: card.pr.name || ""; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold; horizontalAlignment: Text.AlignHCenter }
            Words { width: parent.width; text: qsTr("Right here, with the case open"); color: card.t.muted; horizontalAlignment: Text.AlignHCenter }
        }
        Row {
            visible: card.kind === "case"
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 34
            EarbudBattery { across: 62; part: "left"; shape: card.shape; label: qsTr("Left"); level: card.pr.left ? card.pr.left.level : -1; charging: !!card.pr.left && card.pr.left.charging }
            EarbudBattery { across: 62; part: "right"; shape: card.shape; label: qsTr("Right"); level: card.pr.right ? card.pr.right.level : -1; charging: !!card.pr.right && card.pr.right.charging }
            EarbudBattery { across: 62; part: "box"; shape: card.shape; label: qsTr("Case"); level: card.pr.box ? card.pr.box.level : -1; charging: !!card.pr.box && card.pr.box.charging }
        }
        Item {
            visible: card.kind === "case" && card.pr.bySelf !== true
            width: parent.width; height: Math.max(byself.height, bywords.implicitHeight)
            Words { id: bywords; anchors.verticalCenter: parent.verticalCenter; width: parent.width - byself.width - 12; text: qsTr("Connect by themselves from now on"); font.pixelSize: Theme.fs(13) }
            Toggle { id: byself; property bool want: false; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: bywords.text; checked: want; onToggled: want = !want }
        }
        Row {
            visible: card.kind === "case"
            width: parent.width; spacing: 10
            PushButton { width: (parent.width - 10) / 2; height: 34; text: qsTr("Not now"); onClicked: card.act("later") }
            PushButton { width: (parent.width - 10) / 2; height: 34; primary: true; text: qsTr("Connect"); onClicked: card.act("connect", card.pr.bySelf === true || byself.want) }
        }

        // ---- They connected by themselves ----
        Row {
            visible: card.kind === "line"
            width: parent.width; spacing: 12
            Row {
                id: two
                anchors.verticalCenter: parent.verticalCenter; spacing: -4
                Earbud { visible: card.shape !== "headset"; tall: 40; mirrored: true; shape: card.shape }
                Earbud { tall: 40; shape: card.shape }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - two.width - 12; spacing: 2
                Words { id: lineTitle; width: parent.width; text: qsTr("Connected to %1").arg(card.pr.name || ""); font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Words {
                    width: parent.width; color: card.t.muted; visible: text !== ""
                    text: {
                        const p = card.pr, w = []
                        if (p.one && p.one.level >= 0) w.push(qsTr("Battery %1%").arg(p.one.level))
                        else {
                            if (p.left && p.left.level >= 0) w.push(qsTr("Left %1%").arg(p.left.level))
                            if (p.right && p.right.level >= 0) w.push(qsTr("Right %1%").arg(p.right.level))
                        }
                        const n = p.can && p.can.noise && p.set ? p.set.noise : -1
                        if (n >= 0 && n < 4) w.push([qsTr("Off", "noise control"), qsTr("Noise Cancellation"), card.apple ? qsTr("Transparency") : qsTr("Ambient sound"), qsTr("Adaptive")][n])
                        return w.join(" · ")
                    }
                }
            }
        }

        // ---- A bud came out ----
        PageHero {
            visible: card.kind === "out"
            width: parent.width; height: 158; padding: 0
            hue: "#4F46E5"
            Item {
                width: body.width; height: 158
                EarbudFace { visible: card.shape !== "headset"; anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 1; side: card.item.side || "right"; shape: card.shape }
                Earbud { visible: card.shape === "headset"; anchors.centerIn: parent; tall: 124; shape: "headset" }
            }
        }
        Row {
            visible: card.kind === "out"
            width: parent.width; spacing: 12
            Column {
                width: parent.width - anyway.width - 12; spacing: 2
                anchors.verticalCenter: parent.verticalCenter
                Words { width: parent.width; text: qsTr("Paused"); font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Words {
                    width: parent.width; color: card.t.muted
                    readonly property string song: card.item.title || ""
                    text: card.shape === "headset" ? (song ? qsTr("Put them back on and “%1” goes on.").arg(song) : qsTr("Put them back on and it goes on."))
                        : card.item.side === "left" ? (song ? qsTr("Put the left one back and “%1” goes on.").arg(song) : qsTr("Put the left one back and it goes on."))
                        : (song ? qsTr("Put the right one back and “%1” goes on.").arg(song) : qsTr("Put the right one back and it goes on."))
                }
            }
            PushButton { id: anyway; anchors.verticalCenter: parent.verticalCenter; height: 32; text: qsTr("Play anyway"); onClicked: card.act("anyway") }
        }

        // ---- A battery runs low ----
        Row {
            visible: card.kind === "low"
            width: parent.width; spacing: 14
            Item {
                id: ring
                width: 62; height: 62
                EarbudBattery { across: 62; part: card.item.side === "both" ? "one" : card.item.side || "left"; shape: card.shape; level: card.item.level === undefined ? -1 : card.item.level; label: ""; what: lowTitle.text; height: 62; clip: true }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - ring.width - 14 - 26; spacing: 2
                Words {
                    id: lowTitle
                    width: parent.width; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    text: card.item.side === "left" ? qsTr("The left one is at %1%").arg(card.item.level) : card.item.side === "right" ? qsTr("The right one is at %1%").arg(card.item.level)
                                                    : qsTr("%1: %2% left").arg(card.pr.name || "").arg(card.item.level)
                }
                Words {
                    width: parent.width; color: card.t.muted
                    text: {
                        const o = card.item.other === undefined ? -1 : card.item.other, box = card.pr.can && card.pr.can.caseBattery && card.item.box !== 0
                        const s = o < 0 ? "" : card.item.side === "left" ? qsTr("The right one has %1%.").arg(o) : qsTr("The left one has %1%.").arg(o)
                        return (s + " " + (box ? qsTr("The case charges them.") : qsTr("Charge them soon."))).trim()
                    }
                }
            }
            Close { anchors.top: parent.top }
        }

        // ---- When something's off ----
        Row {
            id: off
            visible: ["elsewhere", "silent", "mic", "nocase"].indexOf(card.kind) >= 0
            width: parent.width; spacing: 14
            PageHero {
                id: offPic
                width: 128; height: Math.max(122, offWords.implicitHeight); padding: 0
                hue: "#4F46E5"
                Item {
                    width: 128; height: offPic.height
                    Earbud { visible: card.kind === "elsewhere" || (card.kind === "silent" && card.shape === "headset"); anchors.centerIn: parent; anchors.horizontalCenterOffset: card.kind === "elsewhere" ? -22 : 0; tall: 74; shape: card.shape }
                    Rectangle {
                        visible: card.kind === "elsewhere"
                        anchors.centerIn: parent; anchors.horizontalCenterOffset: 32
                        width: 34; height: 62; radius: card.classic ? 0 : 7
                        color: Theme.c.mono ? Theme.c.text : "#1F2937"; border.width: 2; border.color: Theme.c.mono ? Theme.c.text : "#64748B"
                        Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: parent.height - 8; width: 10; height: 2; radius: 1; color: Theme.c.mono ? Theme.c.bg : "#E2E8F0" }
                    }
                    EarbudCase { visible: card.kind === "silent" && card.shape !== "headset"; anchors.centerIn: parent; tall: 84; opened: true; shape: card.shape }
                    PathIcon { visible: card.kind === "mic"; anchors.centerIn: parent; size: 58; lineWidth: 1.5; color: card.t.text; path: "M12 3a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M5.5 11a6.5 6.5 0 0 0 13 0 M12 17.5V21 M4 4l16 16" }
                    EarbudCase { visible: card.kind === "nocase"; anchors.centerIn: parent; tall: 70; shape: card.shape; opacity: 0.45 }
                    PathIcon { visible: card.kind === "nocase"; anchors.centerIn: parent; size: 40; lineWidth: 2.4; color: card.t.text; path: "M5 5l14 14 M19 5L5 19" }
                }
            }
            Column {
                id: offWords
                width: parent.width - offPic.width - 14; spacing: 6
                Item {
                    width: parent.width; height: offTitle.implicitHeight
                    Words {
                        id: offTitle
                        width: parent.width - 24; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                        text: card.kind === "elsewhere" ? qsTr("They’re on %1").arg(card.host)
                            : card.kind === "silent" ? (card.apple ? qsTr("Your AirPods didn’t answer") : qsTr("%1 didn’t answer").arg(card.pr.name || ""))
                            : card.kind === "mic" ? qsTr("The good microphone didn’t start") : qsTr("This computer can’t see the case")
                    }
                    Close { anchors.right: parent.right; y: 4 }
                }
                Words {
                    width: parent.width; color: card.t.muted
                    text: card.kind === "elsewhere" ? (card.item.call ? qsTr("There’s a call on it. When it’s over, disconnect them on it, then connect them here.")
                                                                     : qsTr("They’re playing there. Disconnect them on it, then connect them here."))
                        : card.kind === "silent" ? (card.shape === "headset" ? qsTr("Switch them off and on again, and try once more.") : qsTr("Put them in the case for a few seconds, open it, and try again."))
                        : card.kind === "mic" ? qsTr("Zirah uses headset mode for this call. The music sounds like a phone until it’s over.")
                        : qsTr("Its Bluetooth can’t listen for the case in the background. Connect them with one click in Quick settings.")
                }
                Row {
                    spacing: 8; topPadding: 2
                    PushButton { visible: card.kind === "silent"; primary: true; text: qsTr("Try again"); onClicked: card.act("again") }
                    PushButton { visible: card.kind === "silent"; text: qsTr("Help"); onClicked: { Guide.openHelp("find:earbuds"); card.act("gone") } }
                    PushButton { visible: card.kind === "mic" || card.kind === "nocase" || card.kind === "elsewhere"; text: qsTr("OK"); onClicked: card.act("gone") }
                }
            }
        }
    }
}
