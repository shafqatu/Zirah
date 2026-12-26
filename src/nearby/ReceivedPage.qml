import QtQuick
import Zirah.Ui
import Zirah.Nearby
import Zirah.App
import "Glyphs.js" as G

// Received: what came in, by sender, newest first; messages and links too.
// At the right, where the chosen file came from (as Files' status line says)
// and the week in bars.
Item {
    id: page
    readonly property var t: win.t
    readonly property var c: win.c
    readonly property var received: Nearby.history.filter(h => h.dir === "in").slice().reverse()
    property var selected: null      // {item, entry}

    Item {
        id: header
        width: parent.width; height: 44
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { text: qsTr("Received"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Text { text: qsTr("Saved in %1 · %2 this month").arg(Nearby.homeRelative(win.st.saveDir || "")).arg(win.plural(page.received.length, qsTr("%1 delivery"), qsTr("%1 deliveries"))); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
        }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            FButton { property string command: "clearHistory"; text: qsTr("Clear the list"); visible: page.received.length > 0; onClicked: win.run(command) }
            FButton { property string command: "openFolder"; text: qsTr("Open folder"); onClicked: win.run(command) }
        }
    }

    Text {
        visible: page.received.length === 0
        y: header.height + 40; width: parent.width - 270; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
        text: qsTr("Nothing received yet. Phones send with the LocalSend app; this computer shows up there as “%1”.").arg(win.st.name || "")
        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(13)
    }

    ListView {
        id: list
        y: header.height + 12
        width: parent.width - side.width - 14
        height: parent.height - y
        clip: true
        spacing: 12
        boundsBehavior: Flickable.StopAtBounds
        model: page.received
        delegate: Rectangle {
            id: group
            required property var modelData
            readonly property var e: modelData
            readonly property var items: (e.items || []).filter(i => Nearby.exists(i.path))
            readonly property var photos: items.filter(i => /^image\//.test(i.mime || "") || /\.(jpe?g|png|gif|webp|heic|avif)$/i.test(i.name))
            readonly property var others: items.filter(i => photos.indexOf(i) < 0)
            readonly property string link: e.text ? Nearby.linkIn(e.text) : ""
            width: list.width
            height: col.implicitHeight + 24
            radius: win.c.square ? 0 : 10
            color: page.c.card; border.width: 1; border.color: page.c.cardBorder
            Column {
                id: col
                x: 14; y: 12; width: parent.width - 28
                spacing: 10
                Item {
                    width: parent.width; height: 28
                    Rectangle {
                        width: 28; height: 28; radius: win.c.square ? 0 : 14
                        color: Qt.alpha(page.c.text, 0.07); border.width: win.mono ? 1 : 0; border.color: page.c.text
                        PathIcon { anchors.centerIn: parent; size: 15; path: G.device(group.e.peer ? group.e.peer.type : "", group.e.peer ? group.e.peer.kind : ""); color: page.c.text }
                    }
                    Text {
                        x: 38; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - keyPill.width - 12; elide: Text.ElideRight
                        textFormat: Text.StyledText
                        text: "<b>" + win.deviceName(group.e.peer).replace(/</g, "&lt;") + "</b>  " +
                              [group.e.peer && group.e.peer.platform, win.ago(group.e.time),
                               group.e.text ? (group.link ? qsTr("a link") : qsTr("a message")) : win.plural((group.e.items || []).length, qsTr("%1 item"), qsTr("%1 items")) + (group.e.got ? ", " + Nearby.sizeWords(group.e.got) : "")]
                              .filter(x => x).join(" · ")
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Rectangle {
                        id: keyPill
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        readonly property var p: group.e.peer || ({})
                        readonly property string kind: p.known ? "ok" : "warn"
                        width: keyText.implicitWidth + 16; height: 20; radius: win.c.square ? 0 : 10
                        color: win.soft(kind); border.width: win.mono ? 1 : 0; border.color: page.c.text
                        Text { id: keyText; anchors.centerIn: parent
                               text: parent.p.known ? qsTr("Key matches") : parent.p.proven ? qsTr("New device") : qsTr("Key not shown")
                               color: win.tone(parent.kind); font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                    }
                }
                // Photos
                Flow {
                    visible: group.photos.length > 0
                    width: parent.width; spacing: 8
                    Repeater {
                        model: group.photos.slice(0, 12)
                        delegate: Rectangle {
                            id: photo
                            required property var modelData
                            width: 92; height: 68; radius: win.c.square ? 0 : 5; clip: true
                            Accessible.role: Accessible.Button
                            Accessible.name: modelData.name || ""
                            color: Qt.alpha(page.c.text, 0.06)
                            border.width: page.selected && page.selected.item.path === modelData.path ? 2 : 0
                            border.color: win.fill("accent")
                            Image { anchors.fill: parent; anchors.margins: parent.border.width; source: "file://" + modelData.path; sourceSize.width: 184; sourceSize.height: 136
                                    fillMode: Image.PreserveAspectCrop; asynchronous: true }
                            MouseArea { id: photoMouse; anchors.fill: parent; hoverEnabled: true; onClicked: page.selected = { item: modelData, entry: group.e }; onDoubleClicked: Nearby.openFile(modelData.path) }
                            // Its name (a picture has no words of its own)
                            HoverTip { target: photo; hovered: photoMouse.containsMouse; text: photo.modelData.name || "" }
                        }
                    }
                }
                // Other files; programs called out
                Repeater {
                    model: group.others
                    delegate: Rectangle {
                        required property var modelData
                        width: col.width; height: 40
                        radius: win.c.square ? 0 : 8
                        color: modelData.program ? win.soft("warn", 0.12) : "transparent"
                        border.width: modelData.program ? 1 : 0; border.color: Qt.alpha(win.fill("warn"), 0.45)
                        PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 18; path: modelData.program ? G.pkg : G.fileGlyph(modelData.mime || ""); color: modelData.program ? win.tone("warn") : page.c.text }
                        Column {
                            x: 38; anchors.verticalCenter: parent.verticalCenter; width: parent.width - x - fileButtons.width - 14
                            Text { width: parent.width; elide: Text.ElideMiddle; text: modelData.name + " · " + Nearby.sizeWords(modelData.size)
                                   color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { visible: !!modelData.program; width: parent.width; elide: Text.ElideRight
                                   text: qsTr("A program: kept, marked as from another device. Files never runs it.")
                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        Row {
                            id: fileButtons
                            anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            FButton { text: qsTr("Show"); padding: 10; onClicked: { page.selected = { item: modelData, entry: group.e }; Nearby.showInFiles(modelData.path) } }
                            FButton { visible: !!modelData.program; text: qsTr("Move to Trash"); padding: 10; onClicked: Nearby.trash(modelData.path) }
                        }
                        MouseArea { anchors.fill: parent; z: -1; onClicked: page.selected = { item: modelData, entry: group.e } }
                    }
                }
                // A message, and a link to open on a click
                Rectangle {
                    visible: !!group.e.text
                    width: parent.width; height: msg.implicitHeight + 20
                    radius: win.c.square ? 0 : 8
                    color: Qt.alpha(page.c.text, win.mono ? 0 : 0.05); border.width: win.mono ? 1 : 0; border.color: page.c.text
                    Text { id: msg; x: 12; y: 10; width: parent.width - 24 - copyButton.width - 10; wrapMode: Text.Wrap; textFormat: Text.PlainText
                           text: group.e.text || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                    FButton { id: copyButton; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Copy"); padding: 10
                              onClicked: Clipboard.copy(group.e.text) }
                }
                Rectangle {
                    visible: group.link !== ""
                    width: parent.width; height: 38
                    radius: win.c.square ? 0 : 8
                    color: "transparent"; border.width: 1; border.color: page.c.cardBorder
                    PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 16; path: G.link; color: win.tone("accent") }
                    Text { x: 34; anchors.verticalCenter: parent.verticalCenter; width: parent.width - x - openButton.width - 160; elide: Text.ElideMiddle
                           text: group.link; color: win.tone("accent"); font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                    Text { anchors.right: openButton.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                           text: qsTr("Never opened by itself"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    FButton { id: openButton; anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                              text: qsTr("Open in Firefox"); padding: 10; onClicked: Nearby.openLink(group.link) }
                }
                Text {
                    visible: group.e.status !== "done" && !group.e.text
                    text: group.e.status === "receiving" ? qsTr("Coming in…") : qsTr("Stopped part way: what didn’t finish was not kept.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
    }

    // ---- at the right: where it came from, and the week
    Column {
        id: side
        x: parent.width - width; y: header.height + 12
        width: 250
        spacing: 12
        Rectangle {
            id: whereCard
            width: parent.width; height: where.implicitHeight + 24
            radius: win.c.square ? 0 : 12
            readonly property color hue: win.mono ? page.c.text : "#0D9488"
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: win.mono ? "transparent" : Qt.alpha(whereCard.hue, win.dark ? 0.24 : 0.15) }
                GradientStop { position: 1; color: win.mono ? "transparent" : Qt.alpha(whereCard.hue, win.dark ? 0.12 : 0.07) }
            }
            border.width: 1; border.color: win.mono ? page.c.text : Qt.alpha(hue, 0.3)
            Column {
                id: where
                x: 14; y: 12; width: parent.width - 28
                spacing: 7
                readonly property var sel: page.selected || (page.received.length > 0 && (page.received[0].items || []).length > 0 ? { item: page.received[0].items[0], entry: page.received[0] } : null)
                Text { text: qsTr("WHERE IT CAME FROM"); color: win.tone("ok"); font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                Rectangle {
                    visible: !!where.sel && /^image\//.test(where.sel.item.mime || "")
                    width: parent.width; height: 90; radius: win.c.square ? 0 : 6; clip: true; color: Qt.alpha(page.c.text, 0.06)
                    Image { anchors.fill: parent; source: where.sel && parent.visible ? "file://" + where.sel.item.path : ""; sourceSize.width: 440; fillMode: Image.PreserveAspectCrop; asynchronous: true }
                }
                Text { visible: !!where.sel; width: parent.width; elide: Text.ElideMiddle; text: where.sel ? where.sel.item.name : ""
                       color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Repeater {
                    model: !where.sel ? [] : [
                        { k: qsTr("From"), v: win.deviceName(where.sel.entry.peer) + (where.sel.entry.peer && where.sel.entry.peer.platform ? " (" + where.sel.entry.peer.platform + ")" : "") },
                        { k: qsTr("Through"), v: qsTr("Nearby Share") },
                        { k: qsTr("Key"), v: where.sel.entry.peer && where.sel.entry.peer.key ? where.sel.entry.peer.key : qsTr("not shown") },
                        { k: qsTr("When"), v: Qt.formatDateTime(new Date(where.sel.entry.time * 1000), "ddd d MMM, hh:mm") },
                        { k: qsTr("Network"), v: where.sel.entry.network || "" }
                    ]
                    delegate: Row {
                        required property var modelData
                        spacing: 8
                        Text { width: 58; text: modelData.k; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        Text { width: where.width - 66; wrapMode: Text.Wrap; text: modelData.v; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    }
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: where.sel ? qsTr("Files shows the same in its status bar, as for downloads.") : qsTr("Pick a file to see where it came from.")
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
        Rectangle {
            width: parent.width; height: 190
            radius: win.c.square ? 0 : 10
            color: page.c.card; border.width: 1; border.color: page.c.cardBorder
            readonly property var days: {
                const out = []
                for (let i = 6; i >= 0; i--) {
                    const d = new Date(); d.setHours(0, 0, 0, 0); d.setDate(d.getDate() - i)
                    const end = d.getTime() + 86400000
                    let inn = 0, out_ = 0
                    for (const h of Nearby.history) {
                        if (h.time * 1000 < d.getTime() || h.time * 1000 >= end) continue
                        if (h.dir === "in") inn += h.got || 0; else out_ += h.got || 0
                    }
                    out.push({ label: Qt.formatDate(d, "ddd"), inn: inn, out: out_ })
                }
                return out
            }
            readonly property real peak: Math.max(1, ...days.map(d => d.inn + d.out))
            Text { x: 14; y: 12; text: qsTr("THIS WEEK"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
            Row {
                x: 14; y: 36; width: parent.width - 28; height: 110
                spacing: 8
                Repeater {
                    model: parent.parent.days
                    delegate: Column {
                        required property var modelData
                        width: (parent.width - 48) / 7
                        anchors.bottom: parent.bottom
                        spacing: 4
                        Rectangle { width: parent.width; height: Math.max(0, 88 * modelData.out / parent.parent.parent.peak); color: win.mono ? "transparent" : "#60A5FA"; border.width: win.mono ? 1 : 0; border.color: page.c.text }
                        Rectangle { width: parent.width; height: Math.max(modelData.inn + modelData.out > 0 ? 2 : 0, 88 * modelData.inn / parent.parent.parent.peak); color: win.mono ? page.c.text : "#0D9488" }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: modelData.label; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
            }
            Row {
                x: 14; y: parent.height - 24; spacing: 14
                Row { spacing: 5; Rectangle { width: 9; height: 9; anchors.verticalCenter: parent.verticalCenter; color: win.mono ? page.c.text : "#0D9488" }
                      Text { text: qsTr("Received"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) } }
                Row { spacing: 5; Rectangle { width: 9; height: 9; anchors.verticalCenter: parent.verticalCenter; color: win.mono ? "transparent" : "#60A5FA"; border.width: win.mono ? 1 : 0; border.color: page.c.text }
                      Text { text: qsTr("Sent"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) } }
            }
        }
    }
}
