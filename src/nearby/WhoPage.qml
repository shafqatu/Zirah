import QtQuick
import Zirah.Ui
import Zirah.Nearby
import "Glyphs.js" as G

// Who can send you files: no one, devices you know, or everyone on this
// network for 10 minutes (with the code shown here). Nearby Share listens
// only on networks you trust; elsewhere, "Use here for 10 minutes".
Item {
    id: page
    readonly property var t: win.t
    readonly property var c: win.c
    readonly property bool trusted: !!(win.st.network && win.st.network.trusted)
    readonly property bool onNetwork: !!(win.st.network && win.st.network.id)
    readonly property bool here: (win.st.hereUntil || 0) > win.now
    readonly property real until: win.mode === "everyone" ? (win.st.everyoneUntil || 0) : here ? win.st.hereUntil : 0
    // Device › Your Name on Other Devices…
    function focusName() { nameField.input.forceActiveFocus(); nameField.input.selectAll() }

    Item {
        id: header
        width: parent.width; height: 44
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { text: qsTr("Who can send you files"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Text { text: qsTr("Also in Quick settings. Control Panel › Nearby Share opens this window."); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
        }
    }

    // ---- the three choices, drawn
    Row {
        id: choices
        y: header.height + 12
        width: parent.width
        spacing: 12
        Repeater {
            model: [
                { key: "off", title: qsTr("No one"), sub: qsTr("Nothing can reach Nearby Share. You can still send."), on: [0, 0, 0, 0], links: false },
                { key: "known", title: qsTr("Devices you know"), sub: qsTr("Only keys you kept. Others don’t even see this computer."), on: [1, 0, 0, 1], links: true },
                { key: "everyone", title: qsTr("Everyone here, 10 minutes"), sub: qsTr("Anyone on this network, with the code. Then back to devices you know."), on: [1, 1, 1, 1], links: true }
            ]
            delegate: Rectangle {
                id: choice
                required property var modelData
                readonly property bool on: win.mode === modelData.key
                width: (choices.width - 24) / 3; height: 192
                radius: win.c.square ? 0 : 10
                color: page.c.card
                border.width: on ? 2 : 1
                border.color: on ? win.fill("accent") : page.c.cardBorder
                clip: true
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.title
                Accessible.checked: on
                Rectangle {
                    width: parent.width; height: 104
                    color: choice.on && !win.mono ? Qt.alpha("#0D9488", win.dark ? 0.2 : 0.1) : Qt.alpha(page.c.text, win.mono ? 0 : 0.03)
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
                    Canvas {
                        anchors.fill: parent
                        property bool on: choice.on
                        property var m: choice.modelData
                        onOnChanged: requestPaint()
                        onWidthChanged: requestPaint()
                        onPaint: {
                            const g = getContext("2d"); g.reset()
                            const cx = width / 2, cy = height / 2
                            const spots = [[cx - 80, cy - 26, "#0D9488"], [cx - 80, cy + 26, "#6366F1"], [cx + 80, cy - 26, "#0284C7"], [cx + 80, cy + 26, "#64748B"]]
                            const mono = win.mono
                            for (let i = 0; i < 4; i++) {
                                const s = spots[i], lit = m.on[i] === 1
                                if (lit && m.links) {
                                    g.strokeStyle = mono ? "#000000" : (m.key === "known" ? String(win.fill("ok")) : String(win.fill("accent")))
                                    g.lineWidth = 2; g.setLineDash(m.key === "known" ? [] : [5, 5])
                                    g.beginPath(); g.moveTo(cx + (s[0] - cx) * 0.3, cy + (s[1] - cy) * 0.3); g.lineTo(s[0] + (cx - s[0]) * 0.18, s[1] + (cy - s[1]) * 0.18); g.stroke()
                                }
                                g.setLineDash([])
                                g.globalAlpha = lit ? 1 : 0.3
                                g.fillStyle = mono ? "#FFFFFF" : s[2]
                                g.strokeStyle = mono ? "#000000" : "rgba(255,255,255,0.9)"; g.lineWidth = 1.5
                                g.beginPath(); g.arc(s[0], s[1], 13, 0, Math.PI * 2); g.fill(); g.stroke()
                                g.globalAlpha = 1
                            }
                            g.fillStyle = mono ? "#000000" : "#0F766E"
                            g.beginPath(); g.arc(cx, cy, 20, 0, Math.PI * 2); g.fill()
                            g.strokeStyle = "#FFFFFF"; g.lineWidth = 1.8
                            g.strokeRect(cx - 9, cy - 6, 18, 11); g.beginPath(); g.moveTo(cx - 12, cy + 9); g.lineTo(cx + 12, cy + 9); g.stroke()
                            if (m.key === "off") { g.strokeStyle = mono ? "#000000" : String(win.fill("bad")); g.lineWidth = 2.5; g.setLineDash([5, 4]); g.beginPath(); g.arc(cx, cy, 29, 0, Math.PI * 2); g.stroke() }
                            if (m.key === "everyone") {
                                g.setLineDash([]); g.lineWidth = 3
                                g.strokeStyle = mono ? "rgba(0,0,0,0.2)" : "rgba(245,158,11,0.25)"; g.beginPath(); g.arc(cx, cy, 27, 0, Math.PI * 2); g.stroke()
                                const left = on ? Math.max(0, Math.min(1, (page.until - win.now) / 600)) : 1
                                g.strokeStyle = mono ? "#000000" : "#F59E0B"; g.beginPath(); g.arc(cx, cy, 27, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * left); g.stroke()
                            }
                        }
                    }
                }
                Row {
                    x: 12; y: 114; spacing: 9
                    Rectangle {
                        y: 1; width: 16; height: 16; radius: 8
                        color: choice.on ? "#FFFFFF" : "transparent"
                        border.width: choice.on ? 5 : 1.5
                        border.color: choice.on ? (win.mono ? page.c.text : win.fill("accent")) : Qt.alpha(page.c.text, 0.35)
                    }
                    Column {
                        width: choice.width - 49
                        spacing: 3
                        Text { width: parent.width; elide: Text.ElideRight; text: choice.modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: choice.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
                readonly property string command: "mode:" + modelData.key
                MouseArea { anchors.fill: parent; onClicked: win.run(choice.command) }
            }
        }
    }

    // ---- the code, and the rest
    Rectangle {
        id: codeCard
        y: choices.y + choices.height + 12
        width: parent.width - nets.width - 12
        height: parent.height - y
        radius: win.c.square ? 0 : 12
        readonly property color hue: win.mono ? page.c.text : "#F59E0B"
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: win.mono ? "transparent" : Qt.alpha(codeCard.hue, win.dark ? 0.2 : 0.14) }
            GradientStop { position: 1; color: win.mono ? "transparent" : Qt.alpha(codeCard.hue, win.dark ? 0.08 : 0.05) }
        }
        border.width: 1; border.color: win.mono ? page.c.text : Qt.alpha(hue, 0.35)
        Column {
            x: 16; y: 14; width: parent.width - 32
            spacing: 10
            Text { text: qsTr("The code"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: Nearby.code !== "" ? qsTr("Anyone sending to you types this into LocalSend. It’s new each time, and three wrong tries stop that device for 10 minutes.")
                                         : qsTr("Asked of everyone but devices you know, whenever everyone may send and on any network you don’t trust.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                visible: Nearby.code !== ""
                spacing: 6
                Repeater {
                    model: Nearby.code.split("")
                    delegate: Rectangle {
                        required property string modelData
                        required property int index
                        width: 34; height: 44
                        radius: win.c.square ? 0 : 6
                        color: page.c.fieldBg; border.width: 1; border.color: page.c.fieldBorder
                        Text { anchors.centerIn: parent; text: modelData; color: page.c.fieldText; font.family: page.t.mono || "monospace"; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold }
                    }
                }
            }
            // The 10 minutes, as a bar
            Column {
                visible: page.until > 0
                width: parent.width
                spacing: 5
                Item {
                    width: parent.width; height: 14
                    Text { id: timeLeft; text: qsTr("%1 left").arg(Qt.formatTime(new Date(Math.max(0, page.until - win.now) * 1000), "m:ss")); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    Text { anchors.right: parent.right; width: Math.max(0, Math.min(implicitWidth, parent.width - timeLeft.width - 12)); elide: Text.ElideRight; horizontalAlignment: Text.AlignRight; text: qsTr("then back to devices you know"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                }
                Rectangle {
                    width: parent.width; height: 12; radius: win.c.square ? 0 : 6
                    color: Qt.alpha(page.c.text, 0.1); border.width: win.mono ? 1 : 0; border.color: page.c.text
                    Rectangle { height: parent.height; radius: parent.radius; color: codeCard.hue
                                width: parent.width * Math.max(0, Math.min(1, (page.until - win.now) / 600)) }
                }
            }
            Item { width: 1; height: 4 }
            Row {
                width: parent.width
                spacing: 10
                Column {
                    width: (parent.width - 10) / 2
                    spacing: 4
                    Text { text: qsTr("Your name on other devices"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    Field { id: nameField; width: parent.width; text: win.st.name || ""; onAccepted: Nearby.setName(text); onActiveFocusChanged: if (!activeFocus && text !== win.st.name) Nearby.setName(text) }
                }
                Column {
                    width: (parent.width - 10) / 2
                    spacing: 4
                    Text { text: qsTr("Saved in"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    Rectangle {
                        width: parent.width; height: 30; radius: page.c.fieldRadius
                        color: page.c.fieldBg; border.width: 1; border.color: page.c.fieldBorder
                        PathIcon { x: 9; anchors.verticalCenter: parent.verticalCenter; size: 14; path: G.folder; color: page.c.fieldText }
                        Text { x: 30; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 38; elide: Text.ElideMiddle
                               text: Nearby.homeRelative(win.st.saveDir || ""); color: page.c.fieldText; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                        MouseArea { anchors.fill: parent; onClicked: win.run("openFolder") }
                    }
                }
            }
        }
    }

    // ---- where it listens
    Rectangle {
        id: nets
        x: parent.width - width; y: codeCard.y
        width: 320; height: codeCard.height
        radius: win.c.square ? 0 : 10
        color: page.c.card; border.width: 1; border.color: page.c.cardBorder
        Column {
            x: 14; y: 12; width: parent.width - 28
            spacing: 10
            Text { text: qsTr("WHERE NEARBY SHARE LISTENS"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
            Row {
                spacing: 10
                Rectangle {
                    width: 30; height: 30; radius: win.c.square ? 0 : 15
                    readonly property string kind: page.trusted ? "ok" : "warn"
                    color: win.soft(kind); border.width: win.mono ? 1 : 0; border.color: page.c.text
                    PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.2; path: page.onNetwork && win.st.network.wired ? G.wired : G.wifi; color: win.tone(parent.kind) }
                }
                Column {
                    width: nets.width - 28 - 40
                    Text { width: parent.width; elide: Text.ElideRight; text: page.onNetwork ? win.st.network.name : qsTr("Not on a network"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: !page.onNetwork ? "" : page.trusted ? qsTr("A network you trust · listening") : page.here ? qsTr("Not trusted · open for a while, with the code") : qsTr("Not trusted · Nearby Share is shut here")
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            FButton {
                property string command: "useHere"
                visible: page.onNetwork && !page.trusted && !page.here && win.mode !== "off"
                text: qsTr("Use here for 10 minutes")
                onClicked: win.run(command)
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("On a network you don’t trust, Nearby Share stays shut unless you open it for 10 minutes, and then the code is always asked. Mark networks as trusted in Control Panel › Network; home networks usually are.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15
            }
            Text {
                visible: !!win.st.why
                width: parent.width; wrapMode: Text.Wrap
                text: win.st.why || ""
                color: win.tone("bad"); font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
}
