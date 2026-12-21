import QtQuick
import Zirah.Ui
import "EditorIcons.js" as EIcons

// Copy text's side panel, as in the design: the language, the lines found
// (click one, or drag across several, to copy them), what was copied, Copy
// all and Copy selected, and a word on where the reading happens.
Rectangle {
    id: panel
    required property var editor
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var lines: editor.ocrLines
    // The box the lines sit in (the design's colours; dark versions use their field colour)
    readonly property color boxBg: t.night ? c.fieldBg
        : ({ mono: "#FFFFFF", unix: "#C9CCD6", gray: "#F4F4F4" })[t.style] || "#F8FAFC"
    readonly property color okInk: c.mono ? c.text : (t.night ? c.ok : (({ unix: "#1F5E22", gray: "#1E6B1E" })[t.style] || "#15803D"))
    color: t.cBg
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Text in this picture")
    Rectangle { width: 1; height: parent.height; color: panel.c.divider }

    Column {
        id: top
        x: 16; y: 16
        width: parent.width - 32
        spacing: 12
        Text {
            text: qsTr("Text in this picture")
            color: panel.c.text
            font.family: panel.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        }
        Row {
            spacing: 10
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Language")
                color: panel.c.muted
                font.family: panel.t.font; font.pixelSize: Theme.fs(13)
            }
            Dropdown {
                id: language
                anchors.verticalCenter: parent.verticalCenter
                width: 170; height: 28
                fontSize: 12
                menu: panel.editor.contextMenu
                current: panel.editor.ocrLang
                options: {
                    const codes = panel.editor.ocrEngine.languages()
                    if (codes.length === 0) return [{ value: "eng", label: panel.editor.ocrEngine.languageName("eng") }]
                    return codes.map((code) => ({ value: code, label: panel.editor.ocrEngine.languageName(code) }))
                }
                onPicked: (value) => { panel.editor.ocrLang = value; panel.editor.runOcr() }
            }
        }
    }

    // The lines found
    Rectangle {
        id: box
        anchors.top: top.bottom; anchors.topMargin: 12
        x: 16
        width: parent.width - 32
        height: Math.max(60, Math.min(list.contentHeight + 20, panel.height - y - 12 - bottom.height - 16 - footnote.height - 28))
        radius: panel.c.fieldRadius
        color: panel.boxBg
        border.width: 1
        border.color: panel.c.fieldBorder
        clip: true

        Flickable {
            id: list
            anchors.fill: parent
            anchors.topMargin: 10; anchors.bottomMargin: 10
            contentHeight: rows.height
            boundsBehavior: Flickable.StopAtBounds
            interactive: false     // the mouse picks lines; the wheel and the bar scroll
            Column {
                id: rows
                width: list.width
                Repeater {
                    model: panel.lines
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property bool on: index >= panel.editor.selFrom && index <= panel.editor.selTo
                        width: rows.width
                        height: Math.max(20, label.implicitHeight)
                        color: on ? panel.c.selBg : "transparent"
                        Text {
                            id: label
                            x: 10
                            width: parent.width - 20
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.modelData.text
                            wrapMode: Text.Wrap
                            color: row.on ? panel.c.selText : panel.c.text
                            font.family: panel.t.monoFont; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
            }
            MouseArea {
                width: rows.width; height: rows.height
                property int anchorRow: -1
                function rowAt(y) {
                    let acc = 0
                    for (let i = 0; i < rows.children.length; ++i) {
                        const r = rows.children[i]
                        if (!r.visible || r.height === undefined || r.index === undefined) continue
                        if (y < acc + r.height) return r.index
                        acc += r.height
                    }
                    return panel.lines.length - 1
                }
                onPressed: (e) => {
                    const i = rowAt(e.y)
                    if (i < 0) return
                    anchorRow = (e.modifiers & Qt.ShiftModifier) && panel.editor.selFrom >= 0 ? panel.editor.selFrom : i
                    panel.editor.pickLines(anchorRow, i, false)
                }
                onPositionChanged: (e) => { if (pressed && anchorRow >= 0) panel.editor.pickLines(anchorRow, rowAt(Math.max(0, e.y)), false) }
                onReleased: if (anchorRow >= 0) { panel.editor.copySelectedText(); anchorRow = -1 }
                onWheel: (w) => {
                    list.contentY = Math.max(0, Math.min(list.contentHeight - list.height, list.contentY - w.angleDelta.y / 2))
                }
            }
        }
        ScrollBar { flickable: list; anchors.right: parent.right; height: parent.height }

        // While reading, or when there's nothing
        Text {
            anchors.centerIn: parent
            visible: panel.lines.length === 0
            width: parent.width - 24
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: panel.editor.ocrEngine.busy ? qsTr("Reading the text…")
                : (panel.editor.ocrEngine.error !== "" ? panel.editor.ocrEngine.error : qsTr("No text found in this picture."))
            color: panel.c.muted
            font.family: panel.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    Column {
        id: bottom
        anchors.top: box.bottom; anchors.topMargin: 12
        x: 16
        width: parent.width - 32
        spacing: 12
        Row {
            spacing: 6
            visible: panel.editor.copiedNote !== ""
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.6; path: EIcons.check; color: panel.okInk }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: panel.editor.copiedNote
                color: panel.okInk
                font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
        }
        Row {
            spacing: 8
            PushButton {
                text: qsTr("Copy all")
                primary: true
                height: 32
                enabled: panel.lines.length > 0
                onClicked: panel.editor.copyAllText()
            }
            PushButton {
                text: qsTr("Copy selected")
                height: 32
                enabled: panel.editor.selFrom >= 0
                onClicked: panel.editor.copySelectedText()
            }
        }
    }

    Text {
        id: footnote
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        x: 16
        width: parent.width - 32
        wrapMode: Text.Wrap
        lineHeight: 1.25
        text: qsTr("Read on this computer by Tesseract. Nothing is sent anywhere. Click a line, or drag across lines, to pick what to copy.")
        color: panel.c.muted
        font.family: panel.t.font; font.pixelSize: Theme.fs(12)
    }
}
