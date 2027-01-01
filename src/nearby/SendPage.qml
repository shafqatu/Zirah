import QtQuick
import Zirah.Ui
import Zirah.Nearby
import "Glyphs.js" as G

// Send: the devices nearby drawn around this computer, as on the board.
// Drop files on one (or pick it, then files), or pick files first and then
// devices. Each shows its own progress; a finished send stays on it a minute.
Item {
    id: page
    readonly property var t: win.t
    readonly property var c: win.c
    readonly property var peers: Nearby.peers
    readonly property color teal: win.mono ? c.text : "#0D9488"

    // ---- the header
    Item {
        id: header
        width: parent.width; height: Math.max(44, headWords.implicitHeight)
        // (the words beside the buttons, on two lines when the page is narrow)
        Column {
            id: headWords
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, header.width - headButtons.width - 16)
            spacing: 2
            Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Send"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: qsTr("Phones and computers on this network that run LocalSend"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
        }
        Row {
            id: headButtons
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            // (left out where the page's heading would have no room: it stays in the File menu)
            FButton { id: shareButton; property string command: "shareLink"; text: qsTr("No LocalSend on the phone?"); onClicked: win.run(command)
                      visible: header.width - (shareButton.width + textButton.width + addFilesButton.width + 16) - 16 >= 160 }
            FButton { id: textButton; property string command: "sendText"; text: qsTr("Text or link…"); onClicked: win.run(command) }
            FButton {
                id: addFilesButton
                property string command: "addFiles"
                text: qsTr("Add files…"); primary: true; onClicked: win.run(command)
                HoverHandler { id: addFilesHover }
                HoverTip { target: addFilesButton; hovered: addFilesHover.hovered; command: addFilesButton.command }
            }
        }
    }

    // ---- the room
    Rectangle {
        id: room
        y: header.height + 12
        width: parent.width
        height: Math.max(250, Math.min(330, page.height * 0.5))
        radius: win.c.square ? 0 : 12
        border.width: 1
        border.color: win.mono ? c.text : Qt.alpha(page.teal, win.dark ? 0.38 : 0.28)
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: win.mono ? "transparent" : Qt.alpha(page.teal, win.dark ? 0.24 : 0.16) }
            GradientStop { position: 0.55; color: win.mono ? "transparent" : Qt.alpha(page.teal, win.dark ? 0.09 : 0.06) }
            GradientStop { position: 1; color: win.mono ? "transparent" : Qt.alpha(page.teal, win.dark ? 0.17 : 0.12) }
        }
        clip: true

        // The words at the left
        Column {
            id: words
            x: 18; y: 16
            width: 176
            height: parent.height - 32
            spacing: 8
            Rectangle {
                height: 22; width: netText.implicitWidth + 30
                radius: win.c.square ? 0 : 11
                readonly property bool trusted: !!(win.st.network && win.st.network.trusted)
                color: win.soft(trusted ? "ok" : "warn")
                border.width: win.mono ? 1 : 0; border.color: c.text
                PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.6; path: win.st.network && win.st.network.wired ? G.wired : G.wifi; color: netText.color }
                Text {
                    id: netText
                    x: 23; anchors.verticalCenter: parent.verticalCenter
                    text: !win.st.network || !win.st.network.id ? qsTr("Not on a network")
                        : win.st.network.trusted ? qsTr("%1 · trusted").arg(win.st.network.name) : qsTr("%1 · not trusted").arg(win.st.network.name)
                    color: win.tone(parent.trusted ? "ok" : "warn"); font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
            }
            Text { topPadding: 6; text: qsTr("NEARBY NOW"); color: win.tone("ok"); font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
            Text {
                text: page.peers.length === 1 ? qsTr("1 device") : qsTr("%1 devices").arg(page.peers.length)
                color: c.text; font.family: page.t.font; font.pixelSize: Theme.fs(30); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: Nearby.pending.length > 0 ? qsTr("Now pick a device, or drop more files on one.")
                                                : qsTr("Drop files on a device, or pick it and then the files.")
                color: c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
            }
            Item { width: 1; height: Math.max(0, words.height - y - lookRow.height - hint.height - 8 - 160) }
            Text {
                id: hint
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Not seeing a phone? Open LocalSend on it, on the same network.")
                color: c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Row {
                id: lookRow
                spacing: 6
                FButton { property string command: "lookHarder"; text: qsTr("Look harder"); padding: 10; onClicked: win.run(command) }
                FButton { property string command: "byAddress"; text: qsTr("By address…"); padding: 10; onClicked: win.run(command) }
            }
        }

        // The rings, this computer in the middle, and the devices around it
        Item {
            id: field
            x: words.x + words.width + 14
            width: parent.width - x - 8
            height: parent.height
            readonly property real cx: width / 2
            readonly property real cy: height / 2 - 6
            // Slots around the middle, filled in order
            readonly property var slots: [[-0.35, -0.31], [0.35, -0.31], [-0.35, 0.15], [0.35, 0.15], [0, -0.40], [-0.44, -0.08], [0.44, -0.08], [0.18, 0.18]]
            function pos(i) {
                const s = slots[i % slots.length]
                return Qt.point(cx + s[0] * width, cy + s[1] * height * 1.05)
            }

            Repeater {
                model: [0.24, 0.44, 0.64, 0.84]
                delegate: Rectangle {
                    required property real modelData
                    width: field.width * modelData; height: width
                    x: field.cx - width / 2; y: field.cy - height / 2
                    radius: width / 2
                    color: "transparent"
                    border.width: 1
                    border.color: win.mono ? page.c.text : Qt.alpha(page.teal, win.dark ? 0.25 : 0.22)
                }
            }
            // A line to each device something is going to (dashed while it goes, solid when done)
            Canvas {
                id: lines
                anchors.fill: parent
                readonly property var marks: page.peers.map((p, i) => ({ at: field.pos(i), job: p.job || null }))
                onMarksChanged: requestPaint()
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                onPaint: {
                    const g = getContext("2d")
                    g.reset()
                    for (const m of marks) {
                        if (!m.job) continue
                        const done = m.job.state === "done", going = m.job.state === "sending" || m.job.state === "asking"
                        g.strokeStyle = done ? win.fill("ok") : going ? win.fill("accent") : win.fill("warn")
                        g.lineWidth = m.job.state === "sending" ? 3 : 2
                        g.setLineDash(done ? [] : [6, 5])
                        g.beginPath()
                        g.moveTo(field.cx + (m.at.x - field.cx) * 0.2, field.cy + (m.at.y - field.cy) * 0.2)
                        g.lineTo(field.cx + (m.at.x - field.cx) * 0.78, field.cy + (m.at.y - field.cy) * 0.78)
                        g.stroke()
                    }
                }
            }

            // This computer
            Column {
                x: field.cx - width / 2; y: field.cy - 34
                width: 140
                spacing: 4
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 64; height: 64; radius: win.c.square ? 0 : 32
                    color: win.mono ? page.c.text : Qt.darker(page.teal, win.dark ? 1.4 : 1.25)
                    border.width: 0
                    Rectangle {
                        visible: !win.mono && !win.c.square
                        anchors.centerIn: parent; width: 80; height: 80; radius: 40; z: -1
                        color: Qt.alpha(page.teal, 0.16)
                    }
                    PathIcon { anchors.centerIn: parent; size: 32; lineWidth: 1.7; path: G.laptop; color: win.mono ? page.c.bg : "#FFFFFF" }
                }
                Text { anchors.horizontalCenter: parent.horizontalCenter; text: win.st.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("This computer"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            }

            // Nobody yet
            Text {
                visible: page.peers.length === 0
                x: field.cx - width / 2; y: field.cy + 66
                width: 260; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: win.st.looking === false && Nearby.running ? "" : qsTr("Looking for phones and computers…")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }

            Repeater {
                model: page.peers
                delegate: DeviceBubble {
                    required property var modelData
                    required property int index
                    peer: modelData
                    readonly property point at: field.pos(index)
                    x: at.x - width / 2
                    y: at.y - 31
                }
            }
        }
    }

    // ---- what is picked to send
    Rectangle {
        id: tray
        y: room.y + room.height + 12
        width: parent.width
        height: 70
        radius: win.c.square ? 0 : 10
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        Row {
            x: 14; anchors.verticalCenter: parent.verticalCenter
            spacing: 14
            Item {
                width: Math.min(3, Math.max(1, Nearby.pending.length)) * 23 + 23; height: 46
                anchors.verticalCenter: parent.verticalCenter
                Repeater {
                    model: Nearby.pending.slice(0, 3)
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        x: index * 23; width: 46; height: 46
                        radius: win.c.square ? 0 : 5
                        color: Qt.alpha(page.c.text, 0.07)
                        border.width: 1; border.color: win.dark ? Qt.rgba(1, 1, 1, 0.2) : (win.mono ? page.c.text : "#FFFFFF")
                        clip: true
                        Image {
                            anchors.fill: parent; anchors.margins: 1
                            visible: modelData.image
                            source: modelData.image ? "file://" + modelData.path : ""
                            sourceSize.width: 92; sourceSize.height: 92
                            fillMode: Image.PreserveAspectCrop; asynchronous: true
                        }
                        PathIcon { anchors.centerIn: parent; visible: !modelData.image; size: 22; path: G.fileGlyph(modelData.mime, modelData.dir); color: page.c.text }
                    }
                }
                Rectangle {
                    visible: Nearby.pending.length === 0
                    width: 46; height: 46; radius: win.c.square ? 0 : 5
                    color: "transparent"; border.width: 1.5; border.color: Qt.alpha(page.c.text, 0.25)
                    PathIcon { anchors.centerIn: parent; size: 20; path: G.plus; color: page.c.muted }
                }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: tray.width - 14 - 90 - 14 - trayButtons.width - 28
                spacing: 2
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: Nearby.pending.length === 0 ? qsTr("Nothing picked yet")
                        : Nearby.pending.length === 1 ? Nearby.pending[0].name
                        : Nearby.pending.length === 2 ? qsTr("%1 and %2").arg(Nearby.pending[0].name).arg(Nearby.pending[1].name)
                        : qsTr("%1, %2 and %3 more").arg(Nearby.pending[0].name).arg(Nearby.pending[1].name).arg(Nearby.pending.length - 2)
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: Nearby.pending.length === 0 ? qsTr("Drop files here, or add them; then pick a device above.")
                        : win.plural(Nearby.pending.length, qsTr("%1 item"), qsTr("%1 items")) + " · " + Nearby.sizeWords(Nearby.pending.reduce((a, p) => a + (p.size || 0), 0)) + " · " + qsTr("pick a device above")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
        Row {
            id: trayButtons
            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            FButton { property string command: "clearPending"; visible: Nearby.pending.length > 0; text: qsTr("Clear"); onClicked: win.run(command) }
            FButton {
                id: addMoreButton
                property string command: "addFiles"
                text: qsTr("Add…"); onClicked: win.run(command)
                HoverHandler { id: addMoreHover }
                HoverTip { target: addMoreButton; hovered: addMoreHover.hovered; command: addMoreButton.command }
            }
        }
    }

    // ---- today
    Rectangle {
        y: tray.y + tray.height + 12
        width: parent.width
        height: parent.height - y
        radius: win.c.square ? 0 : 10
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        clip: true
        readonly property var today: {
            const start = new Date(); start.setHours(0, 0, 0, 0)
            return Nearby.history.filter(h => h.time * 1000 >= start.getTime()).slice().reverse()
        }
        Text { id: todayTitle; x: 14; y: 10; text: qsTr("TODAY"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
        Text {
            visible: parent.today.length === 0
            x: 14; y: 34; text: qsTr("Nothing sent or received yet today.")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
        ListView {
            x: 14; y: 30; width: parent.width - 28; height: parent.height - y - 6
            clip: true
            model: parent.today
            boundsBehavior: Flickable.StopAtBounds
            delegate: Item {
                required property var modelData
                required property int index
                readonly property bool out: modelData.dir === "out"
                width: ListView.view.width; height: 36
                Rectangle { visible: index > 0; width: parent.width; height: 1; color: page.c.divider }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 26; height: 26; radius: win.c.square ? 0 : 13
                    color: win.soft(parent.out ? "accent" : "ok")
                    border.width: win.mono ? 1 : 0; border.color: page.c.text
                    PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.4; path: parent.parent.out ? G.up : G.down; color: win.tone(parent.parent.out ? "accent" : "ok") }
                }
                Text {
                    x: 38; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 170; elide: Text.ElideRight
                    textFormat: Text.StyledText
                    readonly property var items: modelData.items || []
                    readonly property string what: modelData.text ? (Nearby.linkIn(modelData.text) !== "" ? qsTr("A link") : qsTr("A message"))
                                                  : items.length === 1 ? items[0].name : win.plural(items.length, qsTr("%1 item"), qsTr("%1 items"))
                    text: "<b>" + what.replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</b> " + (parent.out ? qsTr("to %1") : qsTr("from %1")).arg(win.deviceName(modelData.peer).replace(/</g, "&lt;"))
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    anchors.right: statusPill.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    text: win.ago(modelData.time); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Rectangle {
                    id: statusPill
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    readonly property string s: modelData.status || ""
                    readonly property string kind: s === "done" ? "ok" : s === "receiving" || s === "sending" ? "accent" : "warn"
                    width: Math.max(74, pillText.implicitWidth + 16); height: 20; radius: win.c.square ? 0 : 10
                    color: win.soft(kind); border.width: win.mono ? 1 : 0; border.color: page.c.text
                    Text {
                        id: pillText
                        anchors.centerIn: parent
                        text: parent.s === "done" ? (parent.parent.out ? qsTr("Sent") : qsTr("Received"))
                            : parent.s === "declined" ? qsTr("Said no") : parent.s === "stopped" ? qsTr("Stopped")
                            : parent.s === "receiving" ? qsTr("Coming in") : parent.s === "busy" ? qsTr("Busy") : qsTr("Didn’t go")
                        color: win.tone(parent.kind); font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    }
                }
            }
        }
    }
}
