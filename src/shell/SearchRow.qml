import QtQuick
import Zirah.Ui
import Zirah.Shell
import "SearchSettings.js" as SearchSettings

// One row of the search list: a group's heading, or something found (a
// file, words inside a file, an app, a setting, a sum, Mail, a suggestion),
// up to three photos found by meaning, or a line to read ("note").
Item {
    id: row
    required property var modelData
    required property int index
    property var view: null
    property bool selected: false
    signal picked()
    signal opened(bool alt)
    property int photoAt: 0
    signal photoPicked(int which)
    signal more()               // "All 31 ›"
    readonly property var d: modelData
    readonly property var t: Theme.t
    readonly property bool isHeader: d.kind === "header"
    readonly property bool isNote: d.kind === "note"
    readonly property bool isPhotos: d.kind === "photos"
    readonly property bool plain: !isHeader && !isNote && !isPhotos
    height: isHeader ? (index === 0 ? 22 : 30) : isPhotos ? 104 : isNote ? noteText.implicitHeight + 12 : (d.kind === "ask" ? 52 : Math.max(d.kind === "inside" || d.kind === "means" ? 54 : 42, itsWords.implicitHeight + 6))     // (Nastaliq needs more than Latin letters)

    Text {
        id: noteText
        visible: row.isNote
        x: 8; y: 4; width: parent.width - 16
        wrapMode: Text.Wrap
        text: row.isNote ? row.d.text : ""
        color: row.t.muted; font.family: row.t.font; font.pixelSize: Theme.fs(12)
    }
    // Photos, closest first: the whole tile is the picture
    Row {
        visible: row.isPhotos
        x: 6; y: 5
        spacing: 9
        Repeater {
            model: row.isPhotos ? row.d.items : []
            delegate: Item {
                id: tile
                required property var modelData
                required property int index
                readonly property bool on: row.selected && index === Math.min(row.photoAt, row.d.items.length - 1)
                width: (row.width - 12 - 18) / 3; height: 95
                Rectangle {   // the ring around the picked one
                    visible: tile.on
                    anchors.fill: parent; anchors.margins: -4
                    radius: row.t.popRadius > 0 ? 11 : 0
                    color: "transparent"
                    border.width: 2; border.color: row.t.style === "mono" ? "#000000" : row.t.accent
                }
                RoundPicture {
                    id: tilePicture
                    anchors.fill: parent
                    source: tile.modelData.thumb || ""
                    radius: row.t.popRadius > 0 ? 8 : 0
                    edge: row.t.style === "mono" ? "#000000" : Qt.alpha(row.t.text, 0.12)
                }
                SearchBadge { anchors.centerIn: parent; visible: !tilePicture.ready; size: 40; name: tile.modelData.name || ""; filter: "picture" }
                MouseArea {
                    id: tileMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onEntered: row.photoPicked(tile.index)
                    onClicked: (ev) => { row.photoPicked(tile.index); row.opened((ev.modifiers & Qt.ControlModifier) !== 0) }
                    Accessible.role: Accessible.ListItem
                    Accessible.name: tile.modelData.name || ""
                }
                // The picture's name, which it doesn't show
                HoverTip { target: tile; hovered: tileMouse.containsMouse; text: tile.modelData.name || "" }
            }
        }
    }

    // A group's heading ("TOP HIT", "FILES · All 9 ›")
    Item {
        visible: row.isHeader
        anchors.fill: parent
        Text {
            x: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
            text: (row.d.label || "").toUpperCase()
            color: row.t.muted; font.family: row.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold; font.letterSpacing: 0.6
        }
        Text {
            anchors.right: parent.right; anchors.rightMargin: 6; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
            visible: (row.d.more || "") !== ""
            text: row.d.more || ""
            color: row.t.accent; font.family: row.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
            MouseArea {
                anchors.fill: parent; anchors.margins: -4
                enabled: !!row.d.all
                cursorShape: Qt.PointingHandCursor
                onClicked: row.more()
            }
        }
    }

    Rectangle {
        visible: row.plain
        anchors.fill: parent; anchors.topMargin: 1; anchors.bottomMargin: 1
        radius: row.t.popRadius > 0 ? 7 : 0
        color: row.selected ? (row.t.style === "mono" ? "#000000" : Qt.alpha(row.t.accent, row.t.dark ? 0.28 : 0.13))
                            : (mouse.containsMouse ? row.t.hover : "transparent")
        border.width: row.selected && row.t.style !== "mono" ? 1 : 0
        border.color: Qt.alpha(row.t.accent, 0.35)
    }
    readonly property color ink: selected && t.style === "mono" ? "#FFFFFF" : t.text
    readonly property color inkMuted: selected && t.style === "mono" ? "#FFFFFF" : t.muted

    // The picture on the left
    Item {
        id: pic
        visible: row.plain
        x: 8; anchors.verticalCenter: parent.verticalCenter
        width: 30; height: 30
        SearchBadge {
            visible: row.d.kind === "file" || row.d.kind === "inside" || row.d.kind === "means" || row.d.kind === "photo"
            anchors.centerIn: parent
            size: 28
            name: row.d.name || ""; filter: row.d.filter || ""; thumb: row.d.thumb || ""
        }
        AppTile {
            // An app, or a Control Panel tile that opens one (Zirah Doctor, Task Manager, Disks…): the app's own icon
            readonly property bool appSetting: row.d.kind === "setting" && typeof row.d.app === "string" && row.d.app !== ""
            visible: row.d.kind === "app" || appSetting
            anchors.centerIn: parent
            appId: appSetting ? row.d.app : row.d.app ? (row.d.app.id || "") : ""; icon: !appSetting && row.d.app ? (row.d.app.icon || "") : ""
            badge: row.d.app ? (row.d.app.boxLetter || "") : ""; badgeColor: row.d.app ? (row.d.app.boxHue || "#64748B") : "#64748B"
            size: 28
        }
        FxIcon {
            id: settingIcon
            visible: row.d.kind === "setting" && available
            anchors.centerIn: parent
            iconId: row.d.kind === "setting" && !row.d.app ? (row.d.icon || "") : ""
            size: 28
        }
        // Lend this computer…: the brass key (lendshell.h)
        LendKeyBadge {
            visible: row.d.kind === "lend"
            anchors.centerIn: parent
            size: 28
        }
        // A workflow: its own colour, the app's mark (workflowbridge.h)
        Rectangle {
            visible: row.d.kind === "workflow"
            anchors.centerIn: parent
            width: 28; height: 28
            radius: row.t.popRadius > 0 ? 7 : 0
            color: row.t.style === "mono" ? "#FFFFFF" : /^#[0-9A-Fa-f]{6}$/.test(row.d.hue || "") ? row.d.hue : "#0F766E"
            border.width: row.t.style === "mono" ? 1 : 0
            border.color: "#000000"
            PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 1.9; color: row.t.style === "mono" ? "#000000" : "#FFFFFF"; path: "M3.5 4h7v6h-7z M3.5 14h7v6h-7z M13.5 9h7v6h-7z M10.5 7h1.5v5h1.5 M10.5 17h1.5v-5" }
        }
        Rectangle {
            visible: ["sum", "mail", "suggest", "notsearched", "ask"].includes(row.d.kind) || (row.d.kind === "setting" && !row.d.app && !settingIcon.available)
            anchors.centerIn: parent
            width: 28; height: 28
            radius: row.t.popRadius > 0 ? 7 : 0
            color: row.d.kind === "ask" ? AiLook.mid : (row.t.style === "mono" ? "#FFFFFF" : Qt.alpha(row.t.accent, 0.12))
            border.width: row.t.style === "mono" ? 1 : 0
            border.color: "#000000"
            PathIcon {
                anchors.centerIn: parent
                size: 16; lineWidth: 1.9
                color: row.d.kind === "ask" ? (AiLook.mono ? row.t.popSolid : "#FFFFFF") : (row.t.style === "mono" ? "#000000" : row.t.accent)
                path: ({ sum: "M5 4h14v16H5z M8 8h8 M8 12h2 M12 12h2 M16 12h.01 M8 16h2 M12 16h2 M16 16h.01",
                         mail: "M3 6h18v12H3z M3 7l9 6 9-6",
                         suggest: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20",
                         ask: AiLook.sparkle,
                         setting: "M12 8a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M12 2v3 M12 19v3 M4.2 4.2l2.1 2.1 M17.7 17.7l2.1 2.1 M2 12h3 M19 12h3 M4.2 19.8l2.1-2.1 M17.7 6.3l2.1-2.1",
                         notsearched: row.d.what === "locked" ? "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"
                                      : row.d.what === "network" ? "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01"
                                      : "M4 6h16 M4 12h10 M4 18h6" })[row.d.kind] || ""
            }
        }
    }

    // Its words
    Column {
        id: itsWords
        visible: row.plain
        x: 48; anchors.verticalCenter: parent.verticalCenter
        width: parent.width - x - kindLabel.width - 14
        spacing: 1
        Text {
            width: parent.width; elide: Text.ElideRight
            textFormat: row.d.kind === "file" ? Text.RichText : Text.PlainText
            text: {
                const v = row.view, d = row.d
                switch (d.kind) {
                case "file": return v ? v.markName(d.name || "") : (d.name || "")
                case "inside": case "means": case "photo": return d.name || ""
                case "app": return d.app ? d.app.name : ""
                case "setting": return d.label || ""
                case "sum": return d.refused ? d.expr : d.result
                case "mail": return qsTr("Search Mail for “%1”").arg(d.text)
                case "suggest": return d.text
                case "notsearched": return d.title || ""
                case "ask": return qsTr("Ask Professor: “%1”").arg(v ? v.query : "")
                case "workflow": return d.label || ""
                case "lend": return d.label || ""
                }
                return ""
            }
            color: row.ink; font.family: row.t.font; font.pixelSize: Theme.fs(d.kind === "sum" && !d.refused ? 15 : 13); font.weight: Font.DemiBold
        }
        // Inside files: the words found, marked (rich text, one line: Qt can't
        // elide it, so it's cut after the last word that fits)
        Text {
            id: words
            visible: row.d.kind === "inside" || row.d.kind === "means"
            FontMetrics { id: letters; font: words.font }
            function fitted(s) {
                const wide = t => letters.advanceWidth(t.replace(/[\u0001\u0002]/g, "") + "…")
                if (width <= 0 || wide(s) <= width) return s
                let lo = 0, hi = s.length
                while (lo < hi) { const mid = (lo + hi + 1) >> 1; if (wide(s.slice(0, mid)) <= width) lo = mid; else hi = mid - 1 }
                const cut = s.slice(0, lo).replace(/\s+\S*$/, "")
                return cut + (cut.lastIndexOf("\u0001") > cut.lastIndexOf("\u0002") ? "\u0002" : "") + "…"
            }
            width: parent.width; height: visible ? implicitHeight : 0
            clip: true
            textFormat: Text.RichText
            wrapMode: Text.NoWrap
            maximumLineCount: 1
            text: visible && row.view ? row.view.marked(fitted(String(row.d.snippet || "").replace(/\s+/g, " ")), row.d.kind === "means") : ""
            color: row.inkMuted; font.family: row.t.font; font.pixelSize: Theme.fs(11)
        }
        Text {
            width: parent.width; elide: Text.ElideRight
            text: {
                const v = row.view, d = row.d
                switch (d.kind) {
                case "file": {
                    if (d.drive) return d.where || ""
                    const parts = [d.where || ""]
                    if (d.recent && d.at) parts.push(v ? v.when(d.at) : "")
                    else if (d.mtime) parts.push(v ? v.when(d.mtime) : "")
                    return parts.filter(x => x).join(" · ")
                }
                case "means": return [d.where || "", d.inName ? qsTr("in %1").arg(d.inName) : (d.at && v ? v.when(d.at) : "")].filter(x => x).join(" · ")
                case "photo": return [d.where || "", d.at && v ? v.when(d.at) : ""].filter(x => x).join(" · ")
                case "inside": return (d.where || "") + (d.pages > 1 ? " · " + qsTr("page %1 of %2").arg(d.page).arg(d.pages) : "")
                case "app": return d.detail || (d.app ? (d.app.comment || qsTr("App")) : "")
                case "setting": return d.detail || ""
                case "sum": return d.refused ? qsTr("Currencies: not here") : d.expr
                case "mail": return qsTr("Mail searches its own messages")
                case "suggest": return ((d.count || 0) === 1 ? qsTr("1 file · from words in your own files") : qsTr("%1 files · from words in your own files").arg(d.count || 0))
                case "notsearched": return d.detail || ""
                case "ask": return qsTr("Tab hands Ask Professor your words · it sees no file unless you add one")
                case "workflow": return d.keys ? qsTr("A workflow · or press %1").arg(d.keys) : qsTr("A workflow")
                case "lend": return d.detail || ""
                }
                return ""
            }
            color: row.inkMuted; font.family: row.t.font; font.pixelSize: Theme.fs(11)
        }
    }
    Text {
        id: kindLabel
        visible: row.plain
        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
        text: {
            const d = row.d
            switch (d.kind) {
            case "file": case "inside": case "means": case "photo": return d.label || ""
            case "app": return qsTr("App")
            case "setting": return d.inPlace ? qsTr("Switch") : qsTr("Setting")
            case "sum": return d.refused ? "" : qsTr("Enter copies")
            case "mail": return qsTr("Opens Mail")
            case "notsearched": return d.what === "locked" ? qsTr("Unlock…") : ""
            case "ask": return qsTr("Tab")
            case "workflow": return qsTr("Enter runs it")
            case "lend": return qsTr("Power card")
            }
            return ""
        }
        color: row.inkMuted; font.family: row.t.font; font.pixelSize: Theme.fs(10.5)
    }
    MouseArea {
        id: mouse
        visible: row.plain
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onEntered: row.picked()
        onClicked: (ev) => { row.picked(); row.opened((ev.modifiers & Qt.ControlModifier) !== 0) }
        Accessible.role: Accessible.ListItem
        Accessible.name: row.d.name || row.d.label || (row.d.app ? row.d.app.name : "") || row.d.result || ""
    }
}
