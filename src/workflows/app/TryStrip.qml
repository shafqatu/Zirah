import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// Trying it with a file (canvas step "The diagram"): the file at each box
// along its way, with its size as a bar, and one line on how it ends.
// Nothing outside the try's own folder changes.
Item {
    id: strip
    required property var app
    required property var board
    signal another()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var editor: Workflows.editor
    readonly property var res: editor.tryResult
    readonly property real startSize: res.size || 1

    // The boxes the file went through, in order (out of yes, else no)
    readonly property var path: {
        const out = []
        const nodes = editor.nodes, wires = editor.wires, rn = res.nodes || {}
        let cur = nodes.find((n) => n.isStart)
        const seen = {}
        while (cur && !seen[cur.id] && out.length < 12) {
            seen[cur.id] = true
            out.push(cur)
            const r = rn[cur.id] || {}
            const port = r.out > 0 ? 0 : r.no > 0 ? 1 : 0
            const w = wires.find((x) => x.from === cur.id && x.out === port && rn[x.to] && rn[x.to].in > 0) || wires.find((x) => x.from === cur.id && rn[x.to] && rn[x.to].in > 0)
            cur = w ? nodes.find((n) => n.id === w.to) : null
        }
        return out
    }
    function sampleOf(id) { return (((res.nodes || {})[id] || {}).samples || [])[0] || {} }
    readonly property var lastSize: {
        let s = startSize
        for (const n of path) { const x = sampleOf(n.id); if (x.size) s = x.size }
        return s
    }
    readonly property string savedAs: {
        for (const n of path) { const x = sampleOf(n.id); if (x.saveAs) return x.saveAs }
        return ""
    }

    Row {
        id: top
        x: 16; y: 12
        width: parent.width - 32
        spacing: 10
        Text { anchors.verticalCenter: parent.verticalCenter; text: strip.editor.trying ? qsTr("Trying it…") : qsTr("Trying it with %1").arg(strip.res.file || ""); color: strip.c.text; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; font.family: strip.t.font }
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Nothing changes until you press Run."); color: strip.c.muted; font.pixelSize: Theme.fs(12); font.family: strip.t.font }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 14; y: 8
        spacing: 6
        PushButton { text: qsTr("Choose another file"); fontSize: 12; property string command: "tryFile"; onClicked: strip.another() }
        PushButton { text: qsTr("Close"); fontSize: 12; property string command: "closeTry"; onClicked: { strip.editor.clearTry(); strip.app.under = "runs" } }
    }

    Flickable {
        id: frames
        x: 16; y: 48
        width: parent.width - 32; height: parent.height - y - 56
        contentWidth: frameRow.width
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Row {
            id: frameRow
            spacing: 8
            Repeater {
                model: strip.path
                delegate: Row {
                    id: fr
                    required property var modelData
                    required property int index
                    readonly property var s: strip.sampleOf(modelData.id)
                    readonly property bool isPicture: (modelData.isStart && Workflows.fileKind(strip.res.path || "") === "pictures") || (s.path !== undefined && Workflows.fileKind(s.path) === "pictures")
                    readonly property real size: modelData.isStart ? strip.startSize : (s.size || 0)
                    spacing: 8
                    PathIcon { visible: fr.index > 0; anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -30; path: Icons.chevron; size: 16; color: strip.c.muted; lineWidth: 2.2 }
                    Column {
                        width: 128
                        spacing: 6
                        Rectangle {
                            width: 128; height: 88
                            radius: Tokens.square ? 0 : 8
                            color: Tokens.mono ? Tokens.paper : Tokens.dark ? Qt.rgba(1, 1, 1, 0.05) : Tokens.unix ? "#D3D6DE" : "#FFFFFF"
                            border.width: 1; border.color: strip.c.cardBorder
                            Image {
                                visible: fr.isPicture
                                anchors.centerIn: parent
                                width: 120 * Math.max(0.5, Math.min(1, Math.sqrt(fr.size / strip.startSize))); height: 80 * Math.max(0.5, Math.min(1, Math.sqrt(fr.size / strip.startSize)))
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                sourceSize.width: 240
                                source: fr.isPicture ? "file://" + (fr.modelData.isStart ? strip.res.path : fr.s.path) : ""
                            }
                            Column {
                                visible: !fr.isPicture
                                anchors.centerIn: parent
                                spacing: 5
                                FxIcon { anchors.horizontalCenter: parent.horizontalCenter; visible: (fr.modelData.fx || "") !== "" && !fr.modelData.isIf; iconId: fr.s.saveAs ? "pictures" : (fr.modelData.fx || ""); size: 40 }
                                PathIcon { anchors.horizontalCenter: parent.horizontalCenter; visible: fr.modelData.isIf || (fr.modelData.fx || "") === ""; path: fr.modelData.isIf ? Icons.diamond : Icons.file; size: 28; color: fr.modelData.isIf ? Tokens.toneInk("ok") : strip.c.muted }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: fr.modelData.isIf ? (fr.s.yes ? qsTr("Yes") : qsTr("No")) : fr.s.saveAs ? (fr.s.folder || "") : (fr.s.pages ? qsTr("%1 pages").arg(fr.s.pages) : "")
                                    color: strip.c.text; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.family: strip.t.font
                                    width: 118; elide: Text.ElideMiddle; horizontalAlignment: Text.AlignHCenter
                                }
                            }
                        }
                        Text { width: 128; elide: Text.ElideRight; text: fr.modelData.isStart ? (strip.res.file || "") : fr.s.saveAs ? qsTr("Saved as %1").arg(fr.s.name) : qsTr("After %1").arg(fr.modelData.title); color: strip.c.text; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: strip.t.font }
                        Text {
                            width: 128; elide: Text.ElideRight
                            text: fr.s.w ? qsTr("%1 × %2").arg(fr.s.w).arg(fr.s.h) : fr.s.saveAs ? fr.s.saveAs : ((((strip.res.nodes || {})[fr.modelData.id] || {}).notes || [])[0] || "")
                            color: strip.c.muted; font.pixelSize: Theme.fs(11); font.family: strip.t.font
                        }
                        Rectangle {
                            visible: fr.size > 0
                            width: 128; height: 7; radius: Tokens.square ? 0 : 4
                            color: Theme.c.divider
                            Rectangle { width: parent.width * Math.min(1, fr.size / strip.startSize); height: parent.height; radius: parent.radius; color: fr.index === 0 ? Theme.c.muted : Tokens.kind(fr.modelData.kindOut || "files") }
                        }
                        Text { visible: fr.size > 0; text: Workflows.sizeText(fr.size); color: strip.c.muted; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.family: strip.t.font }
                    }
                }
            }
        }
    }

    // How it ends
    Rectangle {
        visible: !strip.editor.trying && strip.res.file !== undefined
        x: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        width: parent.width - 32; height: 38
        radius: Tokens.square ? 0 : 8
        color: Tokens.soft(strip.res.ok ? "ok" : "bad")
        border.width: 1; border.color: strip.res.ok ? Tokens.ok : Tokens.bad
        Row {
            x: 12; anchors.verticalCenter: parent.verticalCenter
            spacing: 9
            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: strip.res.ok ? Icons.check : Icons.warn; size: 16; lineWidth: 2.2; color: Tokens.toneInk(strip.res.ok ? "ok" : "bad") }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: strip.width - 80; elide: Text.ElideRight
                textFormat: Text.StyledText
                color: strip.c.text; font.pixelSize: Theme.fs(12.5); font.family: strip.t.font
                text: {
                    if (!strip.res.ok) return qsTr("<b>It would stop:</b> %1").arg(strip.res.why || "")
                    if (strip.lastSize < strip.startSize * 0.95)
                        return qsTr("<b>%1 would end up %2 times smaller:</b> %3 → %4%5").arg(strip.res.file).arg(Math.max(1, Math.round(strip.startSize / strip.lastSize)))
                               .arg(Workflows.sizeText(strip.startSize)).arg(Workflows.sizeText(strip.lastSize)).arg(strip.savedAs ? qsTr(", saved as %1").arg(strip.savedAs) : "")
                    return qsTr("<b>It would go all the way through.</b>%1").arg(strip.savedAs ? qsTr(" Saved as %1.").arg(strip.savedAs) : "")
                }
            }
        }
    }
}
