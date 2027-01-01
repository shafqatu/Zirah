import QtQuick
import Zirah.Ui
import Zirah.Office

// Home (the board "Zirah Office: your documents first"): start something
// (blank or from a template), then the recent files as their first pages,
// newest first; a place or a kind from the sidebar narrows the list.
Item {
    id: home
    property string filter: ""
    signal openFile(string path)
    signal viewFile(string path)
    signal newKind(string kind)
    signal useTemplate(var tpl)
    signal showTemplates()
    readonly property var t: Theme.t
    property string kindChip: ""
    property string search: ""
    function focusSearch() { searchField.input.forceActiveFocus(); searchField.input.selectAll() }

    readonly property string heading: ({ "": qsTr("Home", "Zirah Office's start page with all your documents (not the home folder)"), "Documents": qsTr("Documents"), "Desktop": qsTr("Desktop"), "Downloads": qsTr("Downloads"),
                                         "Mail": qsTr("From Mail"), "document": qsTr("Text documents"), "sheet": qsTr("Spreadsheets"),
                                         "slides": qsTr("Presentations") })[filter] || qsTr("Home", "Zirah Office's start page with all your documents (not the home folder)")
    readonly property var shown: {
        const all = Office.files || []
        const s = search.trim().toLowerCase()
        let out = all.filter(f => {
            if (filter === "document" || filter === "sheet" || filter === "slides") { if (f.kind !== filter) return false }
            else if (filter !== "" && f.place !== filter) return false
            if (kindChip !== "" && f.kind !== kindChip) return false
            if (s !== "" && f.name.toLowerCase().indexOf(s) < 0) return false
            return true
        })
        return filter === "" && s === "" ? out.slice(0, 24) : out
    }

    // ---- header ----
    Item {
        id: header
        width: parent.width; height: 64
        Column {
            x: 24; y: 16
            Text { text: home.heading; color: home.t.text; font.family: home.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
            Text { text: home.filter === "" ? Office.today() : home.shown.length === 1 ? qsTr("1 file") : qsTr("%1 files").arg(home.shown.length); color: home.t.muted; font.family: home.t.font; font.pixelSize: Theme.fs(12) }
        }
        Field {
            id: searchField
            anchors.right: parent.right; anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(280, parent.width * 0.32); height: 30
            placeholder: qsTr("Search names")
            onEdited: home.search = text
        }
    }

    Flickable {
        id: flick
        anchors.top: header.bottom; anchors.bottom: notes.top; anchors.bottomMargin: 8
        width: parent.width
        clip: true
        contentHeight: body.implicitHeight + 20
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: body
            x: 24; width: flick.width - 48
            spacing: 10

            // ---- start something ----
            Text {
                visible: home.filter === "" && home.search === ""
                text: qsTr("Start something")
                color: home.t.text; font.family: home.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Flow {
                visible: home.filter === "" && home.search === ""
                width: parent.width
                spacing: 12
                Repeater {
                    model: [{ kind: "document", label: qsTr("Blank document"), app: "writer" }, { kind: "sheet", label: qsTr("Blank spreadsheet"), app: "calc" },
                            { kind: "slides", label: qsTr("Blank presentation"), app: "impress" }]
                    delegate: Item {
                        id: tile
                        width: 104; height: 140
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.label
                        Rectangle {
                            x: 4; width: 96; height: 100
                            radius: Look.boxR
                            color: tileMouse.containsMouse ? Look.hue(Look.kindHue(modelData.kind)).wash : Look.cardSolid
                            border.width: 1; border.color: tileMouse.containsMouse ? Look.hue(Look.kindHue(modelData.kind)).line : Look.cardBorder
                            OfficeIcon { anchors.centerIn: parent; kind: modelData.kind; size: 44 }
                        }
                        Text {
                            y: 106; width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: modelData.label; color: home.t.text; font.family: home.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                        MouseArea { id: tileMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: home.newKind(modelData.app) }
                        // A blank document is also Ctrl+N
                        HoverTip { target: tile; hovered: tileMouse.containsMouse && modelData.app === "writer"; command: "newDocument" }
                    }
                }
                Rectangle { width: 1; height: 100; color: Look.line }
                Repeater {
                    model: (Office.templates || []).filter(t => t.zirah).slice(0, 5)
                    delegate: Item {
                        width: 104; height: 140
                        readonly property string preview: { const f = modelData.files || {}; return f.odt || f.ods || f.odp || f.docx || f.xlsx || f.pptx || "" }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.title
                        Rectangle {
                            x: 4; width: 96; height: 100
                            radius: Look.boxR
                            color: "#FFFFFF"
                            border.width: 1; border.color: tplMouse.containsMouse ? Look.accent : Look.cardBorder
                            Image {
                                anchors.fill: parent; anchors.margins: 6
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                sourceSize: Qt.size(256, 256)
                                source: parent.parent.preview ? "image://officethumb/0/" + encodeURIComponent(parent.parent.preview) : ""
                            }
                        }
                        Text {
                            y: 106; width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: modelData.title; color: home.t.text; font.family: home.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                        MouseArea { id: tplMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: home.useTemplate(modelData) }
                    }
                }
            }

            // ---- Zirah AI, inside the editor (while the assistant is on, until used, hidden or turned off) ----
            Rectangle {
                id: aiCard
                readonly property bool mono: Look.mono
                readonly property bool dark: Look.dark
                visible: (Office.ai || {}).show === true
                width: parent.width; height: visible ? aiWords.implicitHeight + 28 : 0
                radius: Look.boxR
                color: mono ? Look.cardSolid : dark ? Qt.rgba(192 / 255, 132 / 255, 252 / 255, 0.14) : Qt.rgba(147 / 255, 51 / 255, 234 / 255, 0.07)
                border.width: 1
                border.color: mono ? home.t.text : dark ? Qt.rgba(192 / 255, 132 / 255, 252 / 255, 0.45) : Qt.rgba(147 / 255, 51 / 255, 234 / 255, 0.30)
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("The professor can write with you")
                PathIcon {
                    id: aiSpark
                    x: 16; y: 16; size: 20; lineWidth: 1.9
                    path: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z M19 16l.8 2.2L22 19l-2.2.8L19 22l-.8-2.2L16 19l2.2-.8z"
                    color: aiCard.mono ? home.t.text : aiCard.dark ? "#D8B4FE" : "#7E22CE"
                }
                Column {
                    id: aiWords
                    x: 48; y: 14
                    width: parent.width - 64
                    spacing: 6
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("The professor can write with you"); color: home.t.text; font.family: home.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("In any document, pick the sparkle in LibreOffice’s sidebar: write at the cursor, rewrite a selection, a formula in Calc, slides in Impress. It sees only what you hand it, and nothing leaves this computer.")
                        color: home.t.muted; font.family: home.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Row {
                        spacing: 8
                        FButton { text: qsTr("Turn off for Zirah Office"); onClicked: Office.aiCard("off") }
                        FButton { text: qsTr("How it works"); onClicked: Office.aiCard("how") }
                        FButton { text: qsTr("Hide"); onClicked: Office.aiCard("hide") }
                    }
                }
            }

            // ---- the files ----
            Item {
                width: parent.width; height: 34
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    // (the room left of the filter: the words after the heading are cut short, not under it)
                    width: parent.width - (kindFilter.visible ? kindFilter.width + 12 : 0)
                    spacing: 10
                    Text { id: filesHead; text: home.filter === "" ? qsTr("Recent") : qsTr("Files"); color: home.t.text; font.family: home.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { anchors.baseline: parent.children[0].baseline; width: Math.max(0, Math.min(implicitWidth, parent.width - filesHead.width - 10)); elide: Text.ElideRight
                           text: qsTr("first pages drawn by Zirah’s safe reader"); color: home.t.muted; font.family: home.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Segmented {
                    id: kindFilter
                    visible: home.filter === "" || home.filter === "Documents" || home.filter === "Desktop" || home.filter === "Downloads" || home.filter === "Mail"
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    options: [{ label: qsTr("All"), value: "" }, { label: qsTr("Documents"), value: "document" }, { label: qsTr("Sheets"), value: "sheet" }, { label: qsTr("Slides"), value: "slides" }]
                    current: home.kindChip
                    onPicked: (v) => home.kindChip = v
                }
            }
            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    model: home.shown
                    delegate: FileCard {
                        file: modelData
                        onOpen: home.openFile(modelData.path)
                        onLook: home.viewFile(modelData.path)
                    }
                }
            }
            // Nothing yet
            Column {
                visible: home.shown.length === 0 && !Office.scanning
                width: parent.width
                topPadding: 30
                spacing: 6
                OfficeIcon { anchors.horizontalCenter: parent.horizontalCenter; kind: "document"; size: 48; opacity: 0.7 }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: home.search !== "" ? qsTr("No file is called that.") : home.filter === "Mail" ? qsTr("Attachments you open in Mail show here.") : qsTr("Nothing here yet.")
                    color: home.t.muted; font.family: home.t.font; font.pixelSize: Theme.fs(13)
                }
            }
        }
    }

    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: flick.bottom; anchors.margins: 3; width: 10 }

    // ---- the promises, at the bottom ----
    Row {
        id: notes
        anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        x: 24; width: parent.width - 48
        spacing: 10
        Repeater {
            model: [{ icon: "eye", tone: "warn", head: qsTr("Strangers’ files open read-only."), body: qsTr("From Mail or the web: look first, Edit when you trust it.") },
                    { icon: "code", tone: "bad", head: qsTr("No code runs."), body: qsTr("Macros in files are never run, in any app Zirah ships.") },
                    { icon: "cloudoff", tone: "info", head: qsTr("Nothing fetched."), body: qsTr("The editor has no internet; outside pictures stay empty.") }]
            delegate: Rectangle {
                width: (notes.width - 20) / 3; height: 50
                radius: Look.boxR
                color: Look.card; border.width: 1; border.color: Look.cardBorder
                Rectangle {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    width: 24; height: 24; radius: Look.square ? 0 : 12
                    color: Look.mono ? "#FFFFFF" : Look.tone(modelData.tone).soft; border.width: Look.mono ? 1 : 0
                    PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.1; path: Look.icons[modelData.icon]; color: Look.tone(modelData.tone).ink }
                }
                Column {
                    x: 44; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 54
                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.head; color: home.t.text; font.family: home.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.body; color: home.t.muted; font.family: home.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
        }
    }
}
