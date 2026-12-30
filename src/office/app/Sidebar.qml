import QtQuick
import Zirah.Ui
import Zirah.Office

// Zirah Office's sidebar (the board's left column): New, Home, Recent and
// Templates, the places and kinds with their counts, and where editing
// happens. In the viewer it shows the file instead: where it came from and
// what's inside it.
Item {
    id: side
    property string page: "home"
    property string filter: ""
    property var viewing: null
    property var facts: ({})
    signal picked(string page, string filter)
    signal newKind(string kind)
    signal getting()
    signal back()
    readonly property var t: Theme.t
    readonly property var counts: Office.counts
    readonly property var editor: Office.editor
    property bool newOpen: false

    // ---- one row ----
    component NavRow: Item {
        id: row
        property string icon: ""
        property string label: ""
        property string count: ""
        property bool current: false
        property string command: ""      // a command with keys: its tip names them
        signal clicked()
        width: parent ? parent.width : 0
        height: 30
        Accessible.role: Accessible.Button
        Accessible.name: label
        Rectangle {
            anchors.fill: parent
            radius: Look.rowR
            color: row.current ? (Look.mono ? "#000000" : side.t.selBg) : (mouse.containsMouse ? side.t.sideHover : "transparent")
            gradient: row.current && side.t.selGrad.length ? selGrad : null
            Gradient { id: selGrad; GradientStop { position: 0; color: side.t.selGrad[0] || "transparent" } GradientStop { position: 1; color: side.t.selGrad[1] || "transparent" } }
        }
        readonly property color ink: row.current ? (Look.mono ? "#FFFFFF" : side.t.selText) : side.t.sideText
        PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 1.9; path: Look.icons[row.icon] || ""; color: row.current ? row.ink : side.t.sideMuted }
        Text {
            x: 34; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 34 - countText.width - 14
            elide: Text.ElideRight
            text: row.label; color: row.ink
            font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: row.current ? Font.DemiBold : Font.Normal
        }
        Text {
            id: countText
            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
            text: row.count; color: row.current ? row.ink : side.t.sideMuted
            font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
        }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: row.clicked() }
        HoverTip { target: row; hovered: mouse.containsMouse && row.command !== ""; command: row.command }
    }
    component Section: Text {
        width: parent ? parent.width : 0
        leftPadding: 10; topPadding: 12; bottomPadding: 4
        color: side.t.sideMuted
        font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
    }

    Column {
        id: top
        x: 12; y: 14
        width: parent.width - 24
        spacing: 2

        // The app
        Row {
            spacing: 10
            bottomPadding: 12
            OfficeIcon { size: 36; kind: "office" }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text { text: qsTr("Zirah Office"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text { text: qsTr("Documents, sheets, slides"); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5) }
            }
        }

        // ---- the viewer's file ----
        Column {
            visible: !!side.viewing
            width: parent.width
            spacing: 10
            NavRow { icon: "left"; label: qsTr("Home", "Zirah Office's start page with all your documents (not the home folder)"); command: "close"; onClicked: side.back() }
            Rectangle {
                width: parent.width; height: fileRow.implicitHeight + 20
                radius: Look.boxR; color: Look.card; border.width: 1; border.color: Look.cardBorder
                Row {
                    id: fileRow
                    x: 10; y: 10; spacing: 10
                    OfficeIcon { size: 34; kind: side.viewing ? side.viewing.kind : "document" }
                    Column {
                        width: fileRow.parent.width - 64
                        Text { width: parent.width; elide: Text.ElideMiddle; text: side.viewing ? side.viewing.name : ""; color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: side.viewing ? Look.formatWord(side.viewing.format) + " · " + Office.fileSize(side.viewing.size) : ""; color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
            // Where it came from
            Rectangle {
                visible: !!side.viewing && (side.viewing.origin || "") !== ""
                width: parent.width; height: originCol.implicitHeight + 20
                radius: Look.boxR
                color: Look.mono ? "#FFFFFF" : Look.tone("warn").soft
                border.width: 1; border.color: Look.mono ? "#000000" : Look.tone("warn").line
                Column {
                    id: originCol
                    x: 10; y: 10; width: parent.width - 20; spacing: 3
                    Row {
                        spacing: 6
                        PathIcon { size: 14; lineWidth: 2; color: Look.tone("warn").ink; path: Look.icons[side.viewing && side.viewing.origin === "mail" ? "mail" : side.viewing && side.viewing.origin === "drive" ? "drive" : "download"] }
                        Text { text: side.viewing ? side.viewing.originText : ""; color: Look.tone("warn").ink; font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
                        text: !side.viewing ? "" : side.viewing.origin === "mail" ? qsTr("An attachment opened from Mail, %1. Files from other people open read-only first.").arg(Office.when(side.viewing.modified))
                            : side.viewing.origin === "drive" ? qsTr("On a plugged-in drive. Files from drives open read-only first.")
                            : (side.viewing.originHost ? qsTr("Downloaded from %1.").arg(side.viewing.originHost) : qsTr("In Downloads.")) + " " + qsTr("Files from the web open read-only first.")
                    }
                }
            }
            Section { text: qsTr("Inside the file") }
            Repeater {
                model: {
                    const f = side.facts || {}
                    const out = []
                    if (f.locked) out.push({ icon: "lock", tone: "warn", head: qsTr("Locked with a password"), body: qsTr("Only the editor can open it, after you type the password.") })
                    if (f.legacy) out.push({ icon: "info", tone: "none", head: qsTr("An old binary file"), body: qsTr("The safe reader shows its kind only; the editor shows its pages.") })
                    if ((f.macros || 0) > 0) out.push({ icon: "code", tone: "bad", head: f.macros === 1 ? qsTr("Macros: not run") : qsTr("%1 macros: not run").arg(f.macros),
                                                        body: qsTr("Code in the file (%1). Zirah never runs code from documents.").arg(f.macroKind || "") })
                    const pics = (f.outsidePictures || []).length
                    if (pics > 0) out.push({ icon: "picture", tone: "bad", head: pics === 1 ? qsTr("1 outside picture: not fetched") : qsTr("%1 outside pictures: not fetched").arg(pics),
                                             body: qsTr("%1 would learn you opened it.").arg((f.outsideHosts || []).join(", ")) })
                    if ((f.outsideData || 0) > 0) out.push({ icon: "cloudoff", tone: "warn", head: qsTr("Linked data: not fetched"), body: qsTr("Other files or web data it would bring in.") })
                    const links = f.linkCount || 0
                    if (links > 0) out.push({ icon: "link", tone: "warn", head: links === 1 ? qsTr("1 web link: asks first") : qsTr("%1 web links: ask first").arg(links),
                                              body: String((f.links || [])[0] || "").replace(/^https?:\/\//, "") + qsTr(" opens in Firefox only if you say yes.") })
                    if (f.ok !== undefined) out.push({ icon: "check", tone: "ok", head: qsTr("Pages drawn by the safe reader"), body: qsTr("No internet, nothing kept, nothing in the file ran.") })
                    return out
                }
                delegate: Row {
                    width: parent ? parent.width : 0
                    spacing: 8
                    Rectangle {
                        width: 20; height: 20; radius: Look.square ? 0 : 10
                        color: Look.mono ? "#FFFFFF" : Look.tone(modelData.tone).soft
                        border.width: Look.mono ? 1 : 0
                        PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.2; path: Look.icons[modelData.icon]; color: Look.tone(modelData.tone).ink }
                    }
                    Column {
                        width: parent.width - 28
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.head; color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.body; color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }

        // ---- New, and the pages ----
        Column {
            visible: !side.viewing
            width: parent.width
            spacing: 2
            PushButton {
                width: parent.width; height: 32
                primary: true
                text: qsTr("+  New")
                onClicked: side.newOpen = !side.newOpen
            }
            Column {
                visible: side.newOpen
                width: parent.width
                topPadding: 4; bottomPadding: 4
                NavRow { icon: "doc"; label: qsTr("Text document"); command: "newDocument"; onClicked: { side.newOpen = false; side.newKind("writer") } }
                NavRow { icon: "sheet"; label: qsTr("Spreadsheet"); onClicked: { side.newOpen = false; side.newKind("calc") } }
                NavRow { icon: "slides"; label: qsTr("Presentation"); onClicked: { side.newOpen = false; side.newKind("impress") } }
            }
            Item { width: 1; height: 8 }
            NavRow { icon: "home"; label: qsTr("Home", "Zirah Office's start page with all your documents (not the home folder)"); current: side.page === "home" && side.filter === ""; onClicked: side.picked("home", "") }
            NavRow { icon: "clock"; label: qsTr("Recent"); count: String(side.counts.recent || 0); onClicked: side.picked("home", "") }
            NavRow { icon: "templates"; label: qsTr("Templates"); count: String(Office.templates.length); current: side.page === "templates"; onClicked: side.picked("templates", "") }
            Section { text: qsTr("Places") }
            NavRow { icon: "folder"; label: qsTr("Documents"); count: side.counts.Documents ? String(side.counts.Documents) : ""; current: side.page === "home" && side.filter === "Documents"; onClicked: side.picked("home", "Documents") }
            NavRow { icon: "desktop"; label: qsTr("Desktop"); count: side.counts.Desktop ? String(side.counts.Desktop) : ""; current: side.page === "home" && side.filter === "Desktop"; onClicked: side.picked("home", "Desktop") }
            NavRow { icon: "download"; label: qsTr("Downloads"); count: side.counts.Downloads ? String(side.counts.Downloads) : ""; current: side.page === "home" && side.filter === "Downloads"; onClicked: side.picked("home", "Downloads") }
            NavRow { icon: "mail"; label: qsTr("From Mail"); count: side.counts.Mail ? String(side.counts.Mail) : ""; current: side.page === "home" && side.filter === "Mail"; onClicked: side.picked("home", "Mail") }
            Section { text: qsTr("Kinds") }
            NavRow { icon: "doc"; label: qsTr("Text documents"); count: String(side.counts.document || 0); current: side.page === "home" && side.filter === "document"; onClicked: side.picked("home", "document") }
            NavRow { icon: "sheet"; label: qsTr("Spreadsheets"); count: String(side.counts.sheet || 0); current: side.page === "home" && side.filter === "sheet"; onClicked: side.picked("home", "sheet") }
            NavRow { icon: "slides"; label: qsTr("Presentations"); count: String(side.counts.slides || 0); current: side.page === "home" && side.filter === "slides"; onClicked: side.picked("home", "slides") }
        }
    }

    // ---- where editing happens (in a window too short for it under the
    // pages, it waits for more room; the Getting page says the same) ----
    Rectangle {
        visible: !side.viewing && y >= top.y + top.height + 8
        x: 12; width: parent.width - 24
        anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        height: editCol.implicitHeight + 22
        radius: Look.boxR
        color: Look.card; border.width: 1; border.color: Look.cardBorder
        readonly property string state: side.editor.state || "none"
        Column {
            id: editCol
            x: 11; y: 11; width: parent.width - 22; spacing: 5
            Text { text: qsTr("Editing happens in"); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11) }
            Row {
                spacing: 8
                Rectangle {
                    width: 24; height: 24; radius: Look.square ? 0 : 12
                    color: Look.mono ? "#FFFFFF" : Look.tone(parent.parent.parent.state === "on" ? "ok" : "info").soft
                    border.width: Look.mono ? 1 : 0
                    PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2; path: Look.icons.shield; color: Look.tone(editCol.parent.state === "on" ? "ok" : "info").ink }
                }
                Column {
                    Text {
                        text: editCol.parent.state === "on" ? qsTr("LibreOffice %1").arg(side.editor.driver || "26.8")
                            : editCol.parent.state === "installing" ? qsTr("Getting LibreOffice…") : qsTr("LibreOffice, when you edit")
                        color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text { text: qsTr("walled by Zirah · no internet"); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11)
                text: editCol.parent.state === "on" ? qsTr("Word, Excel, PowerPoint and OpenDocument files. Macros never run.")
                    : editCol.parent.state === "installing" ? qsTr("%1% · Zirah’s signed add-on").arg(side.editor.progress || 0)
                    : qsTr("Zirah’s signed add-on, fetched the first time you edit. Looking needs nothing.")
            }
            Text {
                visible: editCol.parent.state !== "on"
                text: editCol.parent.state === "installing" ? qsTr("Show progress") : qsTr("Get it now")
                color: Look.accent; font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.underline: getMouse.containsMouse
                MouseArea { id: getMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: side.getting() }
            }
        }
    }
}
