import QtQuick
import Zirah.Ui
import Zirah.Reader

// A new signature: drawn with the mouse or a pen, or typed in a script
// font. Kept on this computer (~/.local/share/zirah/reader/signatures).
Sheet {
    id: sheet
    required property var win
    title: qsTr("New Signature")
    cardWidth: 460
    property string how: "draw"
    property string ink: "#111827"
    property var strokes: []
    property var currentStroke: null

    function start() {
        how = "draw"
        strokes = []
        currentStroke = null
        typed.text = ""
        pad.requestPaint()
        open()
    }
    function save() {
        const path = how === "draw" ? PdfApp.saveDrawnSignature(strokes, pad.width, pad.height, ink)
                                    : PdfApp.saveTypedSignature(typed.text, ink)
        if (path === "") { win.toast(qsTr("The signature couldn't be saved.")); return }
        close()
        win.stampPath = path
        win.chooseTool("stamp")
        win.note(qsTr("Click where the signature goes"))
    }
    readonly property bool canSave: how === "draw" ? strokes.length > 0 : typed.text.trim() !== ""

    Segmented {
        options: [{ label: qsTr("Draw"), value: "draw" }, { label: qsTr("Type"), value: "type" }]
        current: sheet.how
        onPicked: (v) => { sheet.how = v; if (v === "type") Qt.callLater(() => typed.input.forceActiveFocus()) }
    }

    // The paper to sign on
    Rectangle {
        width: parent.width
        height: 150
        color: "#FFFFFF"
        border.width: 1
        border.color: Theme.t.divider
        radius: Theme.c.fieldRadius
        Rectangle { x: 24; y: parent.height - 38; width: parent.width - 48; height: 1; color: "#94A3B8" }
        Text {
            x: 24; y: parent.height - 32
            text: sheet.how === "draw" ? qsTr("Sign above the line") : qsTr("Preview")
            color: "#64748B"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
        Canvas {
            id: pad
            anchors.fill: parent
            visible: sheet.how === "draw"
            renderStrategy: Canvas.Immediate
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.strokeStyle = sheet.ink
                ctx.lineWidth = 2.6
                ctx.lineCap = "round"; ctx.lineJoin = "round"
                const all = sheet.currentStroke ? sheet.strokes.concat([sheet.currentStroke]) : sheet.strokes
                for (let s = 0; s < all.length; ++s) {
                    const p = all[s]
                    if (p.length < 2) continue
                    ctx.beginPath()
                    ctx.moveTo(p[0], p[1])
                    for (let i = 2; i + 1 < p.length; i += 2) ctx.lineTo(p[i], p[i + 1])
                    if (p.length === 2) ctx.lineTo(p[0] + 0.5, p[1])
                    ctx.stroke()
                }
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.CrossCursor
                onPressed: (e) => { sheet.currentStroke = [e.x, e.y]; pad.requestPaint() }
                onPositionChanged: (e) => {
                    if (!sheet.currentStroke) return
                    const s = sheet.currentStroke
                    const dx = e.x - s[s.length - 2], dy = e.y - s[s.length - 1]
                    if (dx * dx + dy * dy < 2) return
                    s.push(e.x, e.y)
                    pad.requestPaint()
                }
                onReleased: { sheet.strokes = sheet.strokes.concat([sheet.currentStroke]); sheet.currentStroke = null; pad.requestPaint() }
            }
        }
        Text {
            visible: sheet.how === "type"
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height - 38 - height + 14
            width: parent.width - 40
            horizontalAlignment: Text.AlignHCenter
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 16
            text: typed.text
            color: sheet.ink
            font.family: PdfApp.scriptFont
            font.italic: PdfApp.scriptFont.startsWith("DejaVu")
            font.pixelSize: 54
        }
    }
    Field {
        id: typed
        visible: sheet.how === "type"
        width: parent.width
        placeholder: qsTr("Your name")
        onAccepted: if (sheet.canSave) sheet.save()
    }
    Text {
        visible: sheet.how === "type" && PdfApp.scriptFont.startsWith("DejaVu")
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("No handwriting-style font is installed, so this uses italic type.")
        color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    Row {
        spacing: 10
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Ink")
            color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
        Repeater {
            model: [{ color: "#111827", name: qsTr("Black") }, { color: "#1E3A8A", name: qsTr("Blue") }]
            delegate: Rectangle {
                id: inkDot
                required property var modelData
                width: 22; height: 22
                radius: Theme.c.square ? 0 : 11
                color: modelData.color
                border.width: sheet.ink === modelData.color ? 3 : 0
                border.color: Theme.c.accent
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.name
                Accessible.checked: sheet.ink === modelData.color
                MouseArea { id: inkMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { sheet.ink = inkDot.modelData.color; pad.requestPaint() } }
                HoverTip { target: inkDot; hovered: inkMouse.containsMouse; text: inkDot.modelData.name }
            }
        }
    }
    Item {
        width: parent.width
        height: 32
        FButton {
            text: qsTr("Clear")
            visible: sheet.how === "draw"
            enabled: sheet.strokes.length > 0
            onClicked: { sheet.strokes = []; pad.requestPaint() }
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            FButton { text: qsTr("Cancel"); onClicked: sheet.close() }
            FButton { text: qsTr("Save Signature"); primary: true; enabled: sheet.canSave; onClicked: sheet.save() }
        }
    }
}
