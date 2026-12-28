import QtQuick
import Zirah.Ui
import Zirah.Reader
import "Icons.js" as Icons

// The inspector on the right: page and zoom, the markup colour and line
// width, the chosen annotation's comment, redaction, Fill & Sign, and every
// comment in the document. For Markdown: text size, export and pictures.
Rectangle {
    id: insp
    required property var win
    readonly property var pane: win.pane
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool pdf: pane !== null && pane.isPdf && pane.ready
    readonly property var doc: pdf ? pane.doc : null
    readonly property var spec: pdf ? pane.selectedSpec : null
    readonly property var comments: doc !== null && doc.revision >= 0 ? doc.comments() : []
    readonly property string tool: win.tool
    implicitWidth: 252
    color: "transparent"              // on its floating panel, which paints it
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Inspector")

    component SmallButton: Rectangle {
        id: sb
        property string icon: ""
        property string label: ""
        property bool enabled: true
        property string command: ""        // the window's command it runs: its tip names it, with its keys
        property string name: ""           // an icon's words, for the screen reader
        signal clicked()
        width: label !== "" ? lab.implicitWidth + 18 : 28
        height: 28
        radius: insp.c.itemRadius
        color: sm.pressed ? insp.t.press : (sm.containsMouse ? insp.c.hover : "transparent")
        border.width: 1
        border.color: insp.c.sBorder
        opacity: enabled ? 1 : 0.4
        Accessible.role: Accessible.Button
        Accessible.name: label !== "" ? label : name
        PathIcon { visible: sb.icon !== ""; anchors.centerIn: parent; size: 14; lineWidth: Icons.stroke(size); path: sb.icon; color: insp.c.text }
        Text {
            id: lab
            visible: sb.label !== ""
            anchors.centerIn: parent
            text: sb.label
            color: insp.c.sText; font.family: insp.t.font; font.pixelSize: Theme.fs(12)
        }
        MouseArea { id: sm; anchors.fill: parent; hoverEnabled: true; enabled: sb.enabled; onClicked: sb.clicked() }
        HoverTip { target: sb; hovered: sb.command !== "" && sm.containsMouse; command: sb.command; text: sb.label !== "" ? sb.label : sb.name }
    }
    component Para: Text {
        width: parent ? parent.width : 200
        wrapMode: Text.Wrap
        color: insp.c.muted
        font.family: insp.t.font; font.pixelSize: Theme.fs(12)
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.leftMargin: 1
        contentHeight: col.implicitHeight + 28
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        visible: insp.pane !== null && insp.pane.ready

        Column {
            id: col
            x: 14; y: 14
            width: flick.width - 28
            spacing: 10

            // ---- page and zoom ---------------------------------------------------------
            SectionLabel { visible: insp.pdf; text: qsTr("Page") }
            Row {
                visible: insp.pdf
                spacing: 6
                SmallButton { command: "previousPage"; name: qsTr("Previous Page"); icon: Icons.up; enabled: insp.pdf && insp.pane.currentPage > 0; onClicked: insp.win.run(command) }
                Field {
                    id: pageField
                    width: 52
                    text: insp.pdf ? String(insp.pane.currentPage + 1) : ""
                    input.horizontalAlignment: TextInput.AlignHCenter
                    input.validator: NumberValidator { bottom: 1; top: 99999 }
                    name: qsTr("Page number")
                    onAccepted: insp.pane.goToPage(parseInt(text) - 1, 0)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: insp.pdf ? qsTr("of %1").arg(insp.doc.pageCount) : ""
                    color: insp.c.muted; font.family: insp.t.font; font.pixelSize: Theme.fs(13)
                }
                SmallButton { command: "nextPage"; name: qsTr("Next Page"); icon: Icons.down; enabled: insp.pdf && insp.pane.currentPage < insp.doc.pageCount - 1; onClicked: insp.win.run(command) }
            }
            SectionLabel { visible: insp.pane !== null && !insp.pane.isPdf; text: qsTr("Text size") }
            Row {
                spacing: 6
                SmallButton { command: "zoomOut"; name: qsTr("Zoom Out"); icon: Icons.minus; enabled: insp.pane !== null && insp.pane.effectiveZoom > 0.5; onClicked: insp.win.run(command) }
                Text {
                    width: 46
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignHCenter
                    text: insp.pane !== null ? insp.pane.zoomPercent + "%" : ""
                    color: insp.c.accent; font.family: insp.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                SmallButton { command: "zoomIn"; name: qsTr("Zoom In"); icon: Icons.plus; enabled: insp.pane !== null && insp.pane.effectiveZoom < 4; onClicked: insp.win.run(command) }
                SmallButton {
                    visible: insp.pdf
                    label: qsTr("Fit width")
                    command: "fitWidth"
                    border.color: insp.pdf && insp.pane.fitWidth ? insp.c.accent : insp.c.sBorder
                    onClicked: insp.win.run(command)
                }
                SmallButton { visible: insp.pane !== null && !insp.pane.isPdf; label: qsTr("Reset"); command: "actualSize"; onClicked: insp.win.run(command) }
            }

            // ---- style ------------------------------------------------------------------------
            Item { width: 1; height: 4; visible: styleLabel.visible }
            SectionLabel {
                id: styleLabel
                visible: insp.pdf && insp.win.mode !== "pages" && (insp.spec !== null ? insp.spec.type !== "redact" && insp.spec.type !== "stamp" && insp.spec.type !== "other"
                                                                                  : (insp.tool !== "select" && insp.tool !== "redact" && insp.tool !== "stamp"))
                text: qsTr("Style")
            }
            Swatches {
                visible: styleLabel.visible
                readonly property string kind: insp.spec !== null ? insp.spec.type : insp.tool
                pale: Icons.usesFill(kind)
                current: pale ? insp.win.fillSwatch : insp.win.inkSwatch
                onPicked: (i) => insp.win.pickSwatch(i, kind)
            }
            Segmented {
                visible: styleLabel.visible && Icons.strokeTool(insp.spec !== null ? insp.spec.type : insp.tool)
                options: [{ label: qsTr("Thin"), value: 1 }, { label: qsTr("Medium"), value: 2 }, { label: qsTr("Thick"), value: 4 }]
                current: insp.spec !== null ? (insp.spec.width <= 1.25 ? 1 : (insp.spec.width <= 2.5 ? 2 : 4)) : insp.win.penWidth
                onPicked: (v) => {
                    insp.win.penWidth = v
                    if (insp.spec !== null) insp.doc.setAnnotationWidth(insp.spec.id, v)
                }
            }

            // ---- the chosen annotation ---------------------------------------------------------
            Item { width: 1; height: 4; visible: insp.spec !== null }
            SectionLabel { visible: insp.spec !== null; text: insp.spec !== null ? insp.spec.label : "" }
            Para {
                visible: insp.spec !== null && (insp.spec.author !== "" || insp.spec.date !== "")
                text: insp.spec !== null ? [insp.spec.author, insp.spec.date].filter((s) => s !== "").join(" · ") : ""
            }
            Rectangle {
                visible: insp.spec !== null && insp.spec.type !== "redact"
                width: parent.width
                height: Math.max(60, commentEdit.contentHeight + 16)
                radius: insp.c.fieldRadius
                color: insp.c.fieldBg
                border.width: commentEdit.activeFocus ? 2 : 1
                border.color: commentEdit.activeFocus ? insp.c.accent : insp.c.fieldBorder
                TextEdit {
                    id: commentEdit
                    x: 8; y: 8
                    width: parent.width - 16
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    color: insp.c.fieldText
                    selectionColor: insp.c.accent
                    selectedTextColor: "#FFFFFF"
                    font.family: insp.t.font; font.pixelSize: Theme.fs(13)
                    Accessible.name: qsTr("Comment")
                    property string forId: ""
                    readonly property string source: insp.spec !== null ? insp.spec.contents : ""
                    onSourceChanged: if (!activeFocus || forId !== (insp.spec ? insp.spec.id : "")) { text = source; forId = insp.spec ? insp.spec.id : "" }
                    onActiveFocusChanged: if (!activeFocus && insp.spec !== null && forId === insp.spec.id && text !== insp.spec.contents) insp.doc.setAnnotationContents(insp.spec.id, text)
                    Keys.onEscapePressed: { text = source; insp.win.focusPages() }
                    Text {
                        visible: commentEdit.text === "" && !commentEdit.activeFocus
                        text: insp.spec !== null && insp.spec.type === "text" ? qsTr("Text in the box") : qsTr("Add a comment")
                        color: insp.c.muted; font: commentEdit.font
                    }
                }
            }
            Row {
                visible: insp.spec !== null
                spacing: 6
                PushButton {
                    property string command: "delete"
                    text: qsTr("Delete")
                    onClicked: insp.win.run(command)
                }
                PushButton {
                    property string command: "editComment"
                    visible: insp.spec !== null && (insp.spec.type === "note" || insp.spec.type === "text")
                    text: qsTr("Edit…")
                    onClicked: insp.win.run(command)
                }
            }

            // ---- redaction ------------------------------------------------------------------------
            Item { width: 1; height: 4; visible: redactLabel.visible }
            SectionLabel {
                id: redactLabel
                visible: insp.pdf && (insp.tool === "redact" || insp.doc.redactionCount > 0)
                text: qsTr("Redaction")
            }
            Para {
                visible: redactLabel.visible
                text: insp.doc && insp.doc.redactionCount > 0
                      ? (insp.doc.redactionCount === 1 ? qsTr("1 area is marked. The text under it is still there until you apply redactions.")
                                                     : qsTr("%1 areas are marked. The text under them is still there until you apply redactions.").arg(insp.doc.redactionCount))
                      : qsTr("Drag over text, or draw a box, to mark what to remove.")
            }
            PushButton {
                visible: redactLabel.visible && insp.doc.redactionCount > 0
                danger: true
                text: qsTr("Apply Redactions…")
                property string command: "applyRedactions"
                onClicked: insp.win.run(command)
            }
            Para {
                visible: redactLabel.visible && insp.doc.redactionCount > 0
                text: qsTr("Applying turns each marked page into a picture of itself: its text can't be selected or searched any more.")
            }

            // ---- fill and sign ----------------------------------------------------------------------
            Item { width: 1; height: 4; visible: insp.win.mode === "sign" }
            SectionLabel { visible: insp.pdf && insp.win.mode === "sign"; text: qsTr("Fill & Sign") }
            Para {
                visible: insp.pdf && insp.win.mode === "sign"
                text: insp.doc && insp.doc.hasForms ? qsTr("Click a highlighted field on the page to fill it in.")
                                                    : qsTr("This PDF has no form fields. Use the text box tool to type on it.")
            }
            SectionLabel { visible: insp.pdf && insp.win.mode === "sign"; text: qsTr("Signatures") }
            Repeater {
                model: insp.pdf && insp.win.mode === "sign" ? PdfApp.signatures : []
                delegate: Rectangle {
                    id: sig
                    required property var modelData
                    readonly property bool chosen: insp.win.stampPath === modelData.path
                    width: col.width
                    height: 54
                    radius: insp.c.itemRadius
                    color: "#FFFFFF"
                    border.width: chosen ? 2 : 1
                    border.color: chosen ? insp.c.accent : insp.c.cardBorder
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Signature")
                    Image {
                        anchors.fill: parent
                        anchors.margins: 6
                        anchors.rightMargin: 30
                        fillMode: Image.PreserveAspectFit
                        source: sig.modelData.url
                        smooth: true
                        asynchronous: true
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: { insp.win.stampPath = sig.modelData.path; insp.win.chooseTool("stamp") }
                    }
                    Rectangle {
                        anchors.right: parent.right; anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        width: 22; height: 22
                        radius: insp.c.square ? 0 : 11
                        color: dm.containsMouse ? Qt.rgba(0, 0, 0, 0.08) : "transparent"
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Delete signature")
                        PathIcon { anchors.centerIn: parent; size: 12; lineWidth: Icons.stroke(size); path: Icons.close; color: "#475569" }
                        MouseArea {
                            id: dm
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: insp.win.confirmRemoveSignature(sig.modelData.path)
                        }
                        HoverTip { target: dm; hovered: dm.containsMouse; text: qsTr("Delete signature") }
                    }
                }
            }
            IconTile { visible: insp.pdf && insp.win.mode === "sign" && PdfApp.signatures.length === 0; size: 40; path: Icons.sign; fg: "#2563EB"; bg: "#DBEAFE" }
            Para {
                visible: insp.pdf && insp.win.mode === "sign"
                text: PdfApp.signatures.length === 0 ? qsTr("No signatures yet. They're kept on this computer only.")
                                                     : qsTr("Click a signature, then click where it goes.")
            }
            PushButton {
                visible: insp.pdf && insp.win.mode === "sign"
                text: qsTr("New Signature…")
                property string command: "newSignature"
                onClicked: insp.win.run(command)
            }

            // ---- markdown ---------------------------------------------------------------------------
            Item { width: 1; height: 4; visible: insp.pane !== null && !insp.pane.isPdf }
            SectionLabel { visible: insp.pane !== null && !insp.pane.isPdf; text: qsTr("Markdown") }
            Para {
                visible: insp.pane !== null && !insp.pane.isPdf
                text: qsTr("Export the file as a PDF, pictures included, to mark it up, sign or share it.")
            }
            PushButton {
                visible: insp.pane !== null && !insp.pane.isPdf
                text: qsTr("Export as PDF…")
                primary: true
                property string command: "exportPdf"
                onClicked: insp.win.run(command)
            }
            PushButton {
                visible: insp.pane !== null && !insp.pane.isPdf && insp.pane.md !== null
                text: qsTr("Open in Notes to edit")
                property string command: "editInNotes"
                onClicked: insp.win.run(command)
            }
            SectionLabel {
                visible: insp.pane !== null && !insp.pane.isPdf && insp.pane.md !== null && insp.pane.md.remoteImageCount > 0
                text: qsTr("Pictures")
            }
            Para {
                visible: insp.pane !== null && !insp.pane.isPdf && insp.pane.md !== null && insp.pane.md.remoteImageCount > 0
                text: insp.pane !== null && insp.pane.md !== null
                      ? (insp.pane.md.remoteState === "done"
                         ? (insp.pane.md.remoteFailed === 0 ? qsTr("Loaded from the internet for this file.")
                            : (insp.pane.md.remoteFailed === insp.pane.md.remoteImageCount
                               ? qsTr("Couldn't be loaded from the internet.")
                               : qsTr("%1 of %2 couldn't be loaded from the internet.").arg(insp.pane.md.remoteFailed).arg(insp.pane.md.remoteImageCount)))
                         : qsTr("%1 from the internet, not fetched: Zirah Reader has no network. The banner opens them in Firefox.").arg(insp.pane.md.remoteImageCount))
                      : ""
            }

            // ---- comments ----------------------------------------------------------------------------
            Item { width: 1; height: 4; visible: insp.pdf }
            SectionLabel { visible: insp.pdf; text: qsTr("Comments · %1").arg(insp.comments.length) }
            IconTile { visible: insp.pdf && insp.comments.length === 0; size: 40; path: Icons.note; fg: "#0D9488"; bg: "#CCFBF1" }
            Para {
                visible: insp.pdf && insp.comments.length === 0
                text: qsTr("Highlights, notes and drawings you add are listed here.")
            }
            Repeater {
                model: insp.comments
                delegate: Rectangle {
                    id: card
                    required property var modelData
                    readonly property bool chosen: insp.pane.selectedAnnot === modelData.id
                    readonly property string body: modelData.contents !== "" ? modelData.contents
                                                  : (modelData.quote ? "“" + modelData.quote + "”" : "")
                    width: col.width
                    height: cardCol.implicitHeight + 18
                    radius: insp.c.itemRadius
                    color: insp.c.card
                    border.width: chosen ? 2 : 1
                    border.color: chosen ? insp.c.accent : insp.c.cardBorder
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.label + ": " + body
                    Column {
                        id: cardCol
                        x: 10; y: 9
                        width: parent.width - 20
                        spacing: 4
                        Row {
                            width: parent.width
                            spacing: 6
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 10; height: 10; radius: 2
                                color: card.modelData.type === "redact" ? "#000000" : (card.modelData.color || insp.c.muted)
                                border.width: 1; border.color: Qt.rgba(0, 0, 0, 0.15)
                            }
                            Text {
                                text: card.modelData.author === PdfApp.authorName || card.modelData.author === "" ? qsTr("You") : card.modelData.author
                                elide: Text.ElideRight
                                width: Math.min(implicitWidth, parent.width - 90)
                                color: insp.c.text; font.family: insp.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("p. %1").arg(card.modelData.page + 1)
                                color: insp.c.muted; font.family: insp.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                        Text {
                            width: parent.width
                            text: card.body !== "" ? card.body : card.modelData.label
                            wrapMode: Text.Wrap
                            maximumLineCount: 4
                            elide: Text.ElideRight
                            color: card.body !== "" ? insp.c.text : insp.c.muted
                            font.family: insp.t.font; font.pixelSize: Theme.fs(12)
                            lineHeight: 1.15
                        }
                        Text {
                            visible: card.body !== ""
                            text: card.modelData.label + (card.modelData.date ? " · " + card.modelData.date : "")
                            color: insp.c.muted; font.family: insp.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: { insp.win.chooseTool("select"); insp.pane.selectAnnotation(card.modelData.id, true) }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
}
