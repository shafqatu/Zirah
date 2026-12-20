import QtQuick
import Ferrix.Ui
import Ferrix.Files
import Ferrix.Clouds

// What to open on one side: the servers that are connected, used before or
// found on this network, and the places on this computer.
Item {
    id: page
    required property var side
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    onVisibleChanged: if (visible) NetPlaces.browse()
    Component.onCompleted: if (visible) NetPlaces.browse()

    // Connected; then the addresses used before, then computers found here, that aren't
    readonly property var servers: {
        const list = [], seen = {}, hosts = {}
        for (const s of NetPlaces.connected) {
            const inside = s.remote.replace(/^\/+|\/+$/g, "")
            seen[s.kind + s.host + "/" + inside] = true
            hosts[s.kind + s.host] = true
            list.push({ name: s.host, note: s.remote || s.address, live: true, path: s.path })
        }
        for (const address of NetPlaces.recent) {
            const a = NetPlaces.parse(address)
            if (a.error) continue
            const inside = (a.kind === "smb" ? a.share : a.path || "").replace(/^\/+|\/+$/g, "")
            if (seen[a.kind + a.host + "/" + inside]) continue
            seen[a.kind + a.host + "/" + inside] = true
            hosts[a.kind + a.host] = true
            list.push({ name: a.host, note: inside ? "/" + inside : a.user ? a.user + "@" + a.host : qsTr("Used before"), address: address })
        }
        for (const f of NetPlaces.found)
            if (!hosts[f.kind + f.host]) list.push({ name: f.name, note: qsTr("On this network"), address: (f.kind === "smb" ? "smb://" : "sftp://") + f.host + "/" })
        return list.slice(0, 11)
    }
    readonly property var here: {
        const list = [], had = {}
        const add = (p) => { if (p.path && had[p.path]) return; had[p.path] = true; list.push(p) }
        const free = (d) => d.freeText ? qsTr("%1 free").arg(d.freeText) : ""
        add({ name: qsTr("Home"), note: free(FileOps.disk), look: "home", path: FileOps.homePath })
        for (const d of FileOps.drives) {
            if (d.state === "open") add({ name: d.name, note: free(d), look: "drive", path: d.path })
            else if (d.state !== "blank") add({ name: d.name, note: d.state === "locked" ? qsTr("Locked") : qsTr("Not open yet"), look: "drive", path: "", drive: d })
        }
        for (const d of Clouds.drives) if (d.mounted === true) add({ name: d.name, note: qsTr("Cloud drive"), look: "drive", path: d.mount })
        for (const p of FileOps.pins) if (!p.missing) add({ name: p.label, note: qsTr("Pinned"), look: "folder", path: p.path })
        for (const p of FileOps.places.concat(FileOps.macFolders))
            if (p.path.startsWith("/") && p.path !== FileOps.trashPath) add({ name: p.label, note: "", look: "folder", path: p.path })
        return list
    }

    component Heading: Text {
        color: page.c.muted
        font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
    }
    // A server: three boxes of a rack, their lights on when it's connected
    component Rack: Column {
        id: rack
        property bool live: false
        spacing: 3
        Repeater {
            model: 3
            delegate: Rectangle {
                id: box
                required property int index
                width: 56; height: 15
                radius: page.square ? 0 : 4
                color: page.mono ? page.t.cBg : index === 0 ? page.t.folderC1 : page.t.folderC2
                border.width: page.mono || page.t.bevel ? 1 : 0
                border.color: page.mono ? page.t.cText : page.t.docStroke
                readonly property color mark: page.mono ? page.t.cText : "#FFFFFF"
                Rectangle { x: 6; anchors.verticalCenter: parent.verticalCenter; width: 4; height: 4; radius: 2; color: rack.live && !page.mono ? "#22C55E" : box.mark }
                Rectangle { x: 13; anchors.verticalCenter: parent.verticalCenter; width: 4; height: 4; radius: 2; color: box.mark }
                Rectangle { x: 28; anchors.verticalCenter: parent.verticalCenter; width: 21; height: 2; color: box.mark; opacity: 0.8 }
            }
        }
    }
    component Spot: Rectangle {
        id: spot
        property string name: ""
        property string note: ""
        property string look: "folder"     // home, folder, drive, server, add
        property string path: ""
        property bool live: false
        signal clicked()
        width: page.spotW; height: 78 + nameText.implicitHeight + noteText.implicitHeight + 14
        radius: page.square ? 0 : 14
        color: page.mono ? (spotMouse.containsMouse ? page.t.cHover : "transparent")
             : live ? Qt.rgba(accent.r, accent.g, accent.b, (page.t.dark ? 0.2 : 0.08) + (spotMouse.containsMouse ? 0.06 : 0))
             : page.t.dark ? Qt.rgba(1, 1, 1, spotMouse.containsMouse ? 0.11 : 0.05) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, spotMouse.containsMouse ? 0.07 : 0.03)
        readonly property color accent: page.t.accent
        border.width: live || activeFocus ? 2 : 1
        border.color: live || activeFocus ? (page.mono ? page.t.cText : page.t.accent) : (page.mono ? page.t.cText : page.c.divider)
        activeFocusOnTab: true
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        Keys.onSpacePressed: clicked()
        Accessible.role: Accessible.Button
        Accessible.name: name
        Accessible.description: note
        ItemIcon {
            visible: spot.look === "folder" || spot.look === "home" || spot.look === "drive"
            anchors.horizontalCenter: parent.horizontalCenter; y: 12
            width: 68; height: 56
            kind: spot.look
            path: spot.path
            glyph: spot.look === "folder" ? (page.side.host.placeGlyphs[spot.path] || "") : ""
        }
        Rack { visible: spot.look === "server"; live: spot.live; anchors.horizontalCenter: parent.horizontalCenter; y: 15 }
        Rectangle {
            visible: spot.look === "add"
            anchors.horizontalCenter: parent.horizontalCenter; y: 17
            width: 46; height: 46
            radius: page.square ? 0 : 23
            color: page.mono ? "transparent" : page.t.accent
            border.width: page.mono ? 2 : 0
            border.color: page.t.cText
            PathIcon { anchors.centerIn: parent; size: 22; lineWidth: 2.6; path: "M12 5v14 M5 12h14"; color: page.mono ? page.t.cText : page.t.onAccent }
        }
        Text {
            id: nameText
            x: 8; y: 78; width: parent.width - 16
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
            text: spot.name
            textFormat: Text.PlainText
            color: page.c.text
            font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Text {
            id: noteText
            x: 8; anchors.top: nameText.bottom; anchors.topMargin: 3; width: parent.width - 16
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
            text: spot.note || " "
            textFormat: Text.PlainText
            color: page.c.muted
            font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
        }
        MouseArea { id: spotMouse; anchors.fill: parent; hoverEnabled: true; onClicked: spot.clicked() }
    }
    // As many in a row as fit, filling it
    readonly property int across: Math.max(1, Math.floor((width - 44 + 12) / (Math.max(130, Theme.fs(13) * 10.5) + 12)))
    readonly property real spotW: Math.min(180, Math.floor((width - 44 + 12) / across) - 12)

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: column.height + 36
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: column
            x: 22; y: 16
            width: flick.width - 44 + 12
            spacing: 10
            Heading { text: qsTr("Servers") }
            Flow {
                width: parent.width
                spacing: 12
                Repeater {
                    model: page.servers
                    delegate: Spot {
                        required property var modelData
                        look: "server"
                        name: modelData.name; note: modelData.note; live: modelData.live === true
                        onClicked: modelData.path ? page.side.openPlace(modelData.path) : page.side.connectTo(modelData.address)
                    }
                }
                Spot { look: "add"; name: qsTr("Connect…"); note: qsTr("SFTP or Windows"); onClicked: page.side.connectTo("") }
            }
            Item { width: 1; height: 4 }
            Heading { text: qsTr("On this computer") }
            Flow {
                width: parent.width
                spacing: 12
                Repeater {
                    model: page.here
                    delegate: Spot {
                        required property var modelData
                        look: modelData.look; name: modelData.name; note: modelData.note; path: modelData.path
                        onClicked: modelData.path ? page.side.openPlace(modelData.path) : page.side.openDrive(modelData.drive)
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.rightMargin: 1; y: 2; height: parent.height - 4 }
}
