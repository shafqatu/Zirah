import QtQuick
import Zirah.Ui
import Zirah.Print
import Zirah.Office

// The safe viewer (the board "A stranger's file: look first"): files from
// Mail, the web and plugged-in drives open here read-only first. The pages
// are drawn by Zirah's sealed reader from the file's words (no editor
// needed), or exactly by the editor in its own walls once it's here; bars say
// what the reader found (where it came from, macros, outside pictures), and
// Edit anyway opens it in LibreOffice, still with no macros and no internet.
Item {
    id: viewer
    property var file: null
    signal edit(string path)
    signal print(string path)
    signal closed()
    signal openCopy(string path)
    signal savePdf()                 // Save as PDF, Save a copy without it: the window's commands (Main.qml run())
    signal strip()
    readonly property var t: Theme.t
    property var facts: ({})
    property int serial: 0
    property int pageCount: 0
    property string problem: ""
    property bool loading: true
    property string exactPdf: ""
    property bool exactWanted: Office.editor.state === "on"
    readonly property bool exact: exactPdf !== "" && exactPages.count > 0
    readonly property int shownPages: exact ? exactPages.count : pageCount
    property int current: 0
    property bool whyOpen: false

    function reload() {
        if (!file) return
        loading = true; problem = ""; facts = ({}); pageCount = 0; exactPdf = ""
        serial = Office.load(file.path, 980)
        if (exactWanted && !(file.format === "doc" && false)) Office.exact(file.path)
    }
    onFileChanged: reload()
    Component.onCompleted: reload()
    Connections {
        target: Office
        function onLoaded(s, path, f, pages, error) {
            if (s !== viewer.serial) return
            viewer.loading = false
            viewer.facts = f || {}
            viewer.pageCount = pages
            viewer.problem = error !== "" ? error : (f && f.ok === false ? qsTr("Zirah’s safe reader couldn’t read this file: %1.").arg(f.error || "") : "")
        }
        function onExactReady(path, pdf, error) { if (viewer.file && path === viewer.file.path && pdf !== "") viewer.exactPdf = "file://" + pdf }
    }
    PrintPages { id: exactPages; document: viewer.exactPdf ? viewer.exactPdf.replace("file://", "") : "" }

    // ---- the header ----
    Item {
        id: header
        width: parent.width; height: 56
        Row {
            x: 20; anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Text { anchors.verticalCenter: parent.verticalCenter; text: viewer.file ? viewer.file.name : ""; color: viewer.t.text; font.family: viewer.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold; elide: Text.ElideMiddle; width: Math.min(implicitWidth, header.width - 560) }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: roText.implicitWidth + 24; height: 22; radius: Look.square ? 0 : 11
                color: Look.mono ? "#FFFFFF" : Look.tone("warn").soft; border.width: Look.mono ? 1 : 0
                Row { anchors.centerIn: parent; spacing: 4
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.3; path: Look.icons.eye; color: Look.tone("warn").ink }
                    Text { id: roText; text: qsTr("Read-only"); color: Look.tone("warn").ink; font.family: viewer.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold } }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: viewer.loading ? qsTr("Reading…") : viewer.facts.kind === "slides" ? qsTr("Slide %1 of %2").arg(viewer.current + 1).arg(viewer.shownPages)
                                                    : qsTr("Page %1 of %2").arg(viewer.current + 1).arg(viewer.shownPages)
                color: viewer.t.muted; font.family: viewer.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            IconBtn { property string command: "print"; icon: "print"; text: qsTr("Print"); enabled: !viewer.loading && viewer.problem === ""; onClicked: viewer.print(viewer.file.path) }
            IconBtn { property string command: "saveAsPdf"; icon: "pdf"; text: qsTr("Save as PDF"); enabled: !viewer.loading && viewer.problem === ""; onClicked: viewer.savePdf() }
            IconBtn { property string command: "editAnyway"; icon: "edit"; text: qsTr("Edit anyway"); primary: true; onClicked: viewer.edit(viewer.file.path) }
        }
    }

    // ---- what the reader found ----
    Column {
        id: bars
        anchors.top: header.bottom
        x: 20; width: parent.width - 40
        spacing: 6
        component Bar: Rectangle {
            id: bar
            property string tone: "warn"
            property string icon: "info"
            property string text: ""
            property string action: ""
            signal acted()
            width: bars.width; height: barText.implicitHeight + 16
            radius: Look.boxR
            color: Look.mono ? "#FFFFFF" : Look.tone(tone).soft
            border.width: 1; border.color: Look.mono ? "#000000" : Look.tone(tone).line
            PathIcon { x: 12; y: 9; size: 15; lineWidth: 2; path: Look.icons[bar.icon]; color: Look.tone(bar.tone).ink }
            Text {
                id: barText
                x: 36; y: 8; width: parent.width - 48 - (actText.visible ? actText.implicitWidth + 20 : 0)
                wrapMode: Text.Wrap; textFormat: Text.StyledText
                text: bar.text; color: viewer.t.text; font.family: viewer.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                id: actText
                visible: bar.action !== ""
                anchors.right: parent.right; anchors.rightMargin: 12; y: 8
                text: bar.action; color: Look.accent; font.family: viewer.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                font.underline: actMouse.containsMouse
                MouseArea { id: actMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: bar.acted() }
            }
        }
        Bar {
            visible: !!viewer.file && (viewer.file.origin || "") !== ""
            tone: "warn"; icon: viewer.file && viewer.file.origin === "mail" ? "mail" : viewer.file && viewer.file.origin === "drive" ? "drive" : "download"
            text: (viewer.file && viewer.file.origin === "mail" ? qsTr("<b>From Mail, opened read-only.</b>") : viewer.file && viewer.file.origin === "drive" ? qsTr("<b>From a drive, opened read-only.</b>")
                   : qsTr("<b>Downloaded, opened read-only.</b>")) + " " + qsTr("Zirah’s safe reader drew these pages; nothing in the file ran. Edit it once you trust it.")
                  + (viewer.whyOpen ? "<br>" + qsTr("Documents can be made to attack the programs that open them. Here only a small sealed reader looks at the file: it has no internet, can’t write or start anything, and stops if the file misbehaves. Edit anyway opens the editor, which is walled too.") : "")
            action: viewer.whyOpen ? qsTr("Less") : qsTr("Why?")
            onActed: viewer.whyOpen = !viewer.whyOpen
        }
        Bar {
            visible: (viewer.facts.macros || 0) > 0
            tone: "bad"; icon: "code"
            text: qsTr("<b>This file wants to run code (%1).</b> Zirah never runs code from documents, here or in the editor.").arg((viewer.facts.macros || 0) === 1 ? qsTr("macros") : qsTr("%1 macros").arg(viewer.facts.macros))
            action: viewer.facts.canStrip ? qsTr("Save a copy without it") : ""
            onActed: viewer.strip()
        }
        Bar {
            visible: (viewer.facts.outsidePictures || []).length > 0
            tone: "info"; icon: "cloudoff"
            text: qsTr("<b>%1 not fetched.</b> It would tell %2 that you opened the file.")
                    .arg((viewer.facts.outsidePictures || []).length === 1 ? qsTr("1 outside picture") : qsTr("%1 outside pictures").arg((viewer.facts.outsidePictures || []).length))
                    .arg((viewer.facts.outsideHosts || []).join(", "))
        }
        Bar {
            visible: !!viewer.facts.locked
            tone: "warn"; icon: "lock"
            text: qsTr("<b>Locked with a password.</b> Its pages show in the editor after you type the password.")
        }
        Bar {
            visible: !!viewer.facts.legacy && !viewer.exact
            tone: "info"; icon: "info"
            text: Office.editor.state === "on" ? qsTr("<b>An old binary file.</b> The editor is drawing its pages in its own walls…")
                                               : qsTr("<b>An old binary file (.%1).</b> Zirah’s safe reader shows only its kind; the editor shows its pages, in walls of its own.").arg(viewer.facts.format || "")
        }
        Bar {
            visible: viewer.problem !== ""
            tone: "bad"; icon: "warn"
            text: viewer.problem
        }
        Item { width: 1; height: 4 }
    }

    // ---- the pages ----
    Rectangle {
        id: desk
        anchors.top: bars.bottom; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        x: 20; width: parent.width - 40 - strip.width - 12
        radius: Look.boxR
        color: Look.mono ? "#FFFFFF" : (Look.dark ? Qt.rgba(0, 0, 0, 0.25) : Look.mix(Theme.c.bg, "#64748B", 0.08))
        border.width: Look.mono ? 1 : 0
        clip: true
        ListView {
            id: list
            anchors.fill: parent; anchors.margins: 16
            spacing: 18
            model: viewer.shownPages
            boundsBehavior: Flickable.StopAtBounds
            onContentYChanged: { const i = indexAt(width / 2, contentY + height / 3); if (i >= 0) viewer.current = i }
            delegate: Item {
                width: list.width
                readonly property real ratio: viewer.exact ? (exactPages.aspect > 0 ? exactPages.aspect : 0.707) : (pageImg.implicitWidth > 0 ? pageImg.implicitWidth / pageImg.implicitHeight : 0.707)
                readonly property real w: Math.min(list.width - 8, viewer.facts.kind === "slides" || ratio > 1 ? list.width - 8 : 760)
                height: w / ratio
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.w; height: parent.height
                    color: "#FFFFFF"
                    border.width: Look.mono ? 1 : 0; border.color: "#000000"
                    Rectangle { z: -1; anchors.fill: parent; anchors.topMargin: 3; anchors.leftMargin: Look.classic || Look.mono ? 4 : 0; anchors.rightMargin: Look.classic || Look.mono ? -4 : 0; anchors.bottomMargin: -4
                                color: Look.mono ? "#000000" : Qt.rgba(0, 0, 0, Look.dark ? 0.4 : 0.12) }
                    Image {
                        id: pageImg
                        visible: !viewer.exact
                        anchors.fill: parent
                        source: viewer.exact ? "" : "image://officepage/" + viewer.serial + "/" + index
                        cache: false
                        smooth: true; mipmap: true
                        fillMode: Image.PreserveAspectFit
                    }
                    PrintPage { visible: viewer.exact; anchors.fill: parent; pages: viewer.exact ? exactPages : null; index: model.index }
                }
            }
        }
        ScrollBar { flickable: list; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 3; width: 10 }
        Column {
            visible: viewer.loading
            anchors.centerIn: parent
            spacing: 8
            OfficeIcon { anchors.horizontalCenter: parent.horizontalCenter; kind: viewer.file ? viewer.file.kind : "document"; size: 46 }
            Text { text: qsTr("Zirah’s safe reader is drawing the pages…"); color: viewer.t.muted; font.family: viewer.t.font; font.pixelSize: Theme.fs(12.5) }
        }
    }
    // ---- page pictures down the side ----
    Item {
        id: strip
        anchors.right: parent.right; anchors.rightMargin: 20
        anchors.top: desk.top; anchors.bottom: desk.bottom
        width: viewer.shownPages > 1 ? 120 : 0
        visible: width > 0
        ListView {
            id: thumbs
            anchors.fill: parent
            spacing: 10
            clip: true
            model: viewer.shownPages
            delegate: Item {
                width: thumbs.width
                height: thumbBox.height + 20
                Rectangle {
                    id: thumbBox
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: viewer.facts.kind === "slides" || viewer.facts.kind === "sheet" ? 110 : 84
                    height: viewer.facts.kind === "slides" ? 62 : viewer.facts.kind === "sheet" ? 78 : 118
                    color: "#FFFFFF"
                    border.width: index === viewer.current ? 2 : 1
                    border.color: index === viewer.current ? Look.accent : Look.cardBorder
                    Image { visible: !viewer.exact; anchors.fill: parent; anchors.margins: 2; fillMode: Image.PreserveAspectFit; source: viewer.exact ? "" : "image://officepage/" + viewer.serial + "/" + index; sourceSize.width: 200; smooth: true }
                    PrintPage { visible: viewer.exact; anchors.fill: parent; anchors.margins: 2; pages: viewer.exact ? exactPages : null; index: model.index }
                }
                Text { anchors.top: thumbBox.bottom; anchors.topMargin: 2; anchors.horizontalCenter: parent.horizontalCenter; text: index + 1; color: viewer.t.muted; font.family: viewer.t.font; font.pixelSize: Theme.fs(10.5) }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: list.positionViewAtIndex(index, ListView.Beginning) }
            }
        }
    }
    Text {
        visible: viewer.exact || (Office.editor.state === "on" && !viewer.loading)
        anchors.right: desk.right; anchors.bottom: desk.bottom; anchors.margins: 8
        text: viewer.exact ? qsTr("Exact pages, drawn by LibreOffice in a sealed room with no internet") : qsTr("Pages drawn from the words; exact pages are on their way")
        color: viewer.t.muted; font.family: viewer.t.font; font.pixelSize: Theme.fs(10.5)
    }
}
