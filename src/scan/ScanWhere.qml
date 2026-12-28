import QtQuick
import Zirah.Ui
import Zirah.Scan
import "Icons.js" as Icons

// "Where they go" (the board's "From Zirah Reader"): Zirah Reader asked for
// these pages, so instead of Save as the right panel says where in its PDF
// they go: after, before or in place of a page; a strip of drawn pages shows
// it, "6 pages now → 9 after". "Or save a new PDF" lets the pages go their
// own way; "Put them in" sends them back as one change.
Column {
    id: box
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var scan: win.scan
    readonly property int pages: win.forReader.pages || 0
    readonly property int adding: ScanSession.count
    readonly property int after: pages + adding - (scan.where === "instead" ? 1 : 0)
    spacing: 9

    Text {
        text: qsTr("Where they go")
        color: box.c.text; font.family: box.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Repeater {
        model: [{ id: "after", label: qsTr("After page") }, { id: "before", label: qsTr("Before page") }, { id: "instead", label: qsTr("In place of page") }]
        Rectangle {
            id: choice
            required property var modelData
            readonly property bool on: box.scan.where === modelData.id
            width: box.width; height: 38; radius: box.c.radius
            color: on ? (box.c.mono ? "#FFFFFF" : Qt.rgba(box.c.accent.r, box.c.accent.g, box.c.accent.b, 0.12)) : box.c.card
            border.width: on ? (box.c.mono ? 3 : 2) : 1; border.color: on ? box.c.accent : box.c.divider
            Accessible.role: Accessible.RadioButton; Accessible.name: modelData.label; Accessible.checked: on
            MouseArea { anchors.fill: parent; onClicked: box.scan.where = choice.modelData.id }
            Rectangle {
                x: 10; anchors.verticalCenter: parent.verticalCenter
                width: 16; height: 16; radius: 8
                color: choice.on ? "#FFFFFF" : "transparent"
                border.width: choice.on ? 5 : 1.5; border.color: choice.on ? box.c.accent : box.c.muted
            }
            Text {
                x: 34; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 34 - stepper.width - 12
                elide: Text.ElideRight
                text: choice.modelData.label
                color: box.c.text; font.family: box.t.font; font.pixelSize: Theme.fs(13)
            }
            Row {
                id: stepper
                anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                PushButton {
                    id: lessButton
                    padding: 8; implicitWidth: 30; enabled: choice.on && box.scan.wherePage > 1; onClicked: box.scan.wherePage--
                    PathIcon { anchors.centerIn: parent; size: 14; lineWidth: Icons.stroke(size); path: Icons.minus; color: parent.c.sText }
                    Accessible.name: qsTr("Previous")
                    HoverHandler { id: lessHover }
                    HoverTip { target: lessButton; hovered: lessHover.hovered && lessButton.enabled; text: qsTr("Previous") }
                }
                Text {
                    width: 26; anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignHCenter
                    text: choice.on ? box.scan.wherePage : "–"
                    color: box.c.text; font.family: box.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                PushButton {
                    id: moreButton
                    padding: 8; implicitWidth: 30; enabled: choice.on && box.scan.wherePage < box.pages; onClicked: box.scan.wherePage++
                    PathIcon { anchors.centerIn: parent; size: 14; lineWidth: Icons.stroke(size); path: Icons.plus; color: parent.c.sText }
                    Accessible.name: qsTr("Next")
                    HoverHandler { id: moreHover }
                    HoverTip { target: moreButton; hovered: moreHover.hovered && moreButton.enabled; text: qsTr("Next") }
                }
            }
        }
    }

    // The PDF's pages, drawn: the new ones in the accent where they go
    Rectangle {
        width: parent.width
        height: 92
        radius: box.c.radius
        color: box.c.card
        border.width: 1; border.color: box.c.cardBorder
        // At most nine pages drawn, around where the new ones go
        readonly property var strip: {
            const out = []
            const at = box.scan.wherePage
            const where = box.scan.where
            for (let p = 1; p <= box.pages; ++p) {
                if (p === at && where === "before") for (let i = 0; i < Math.max(1, box.adding); ++i) out.push({ kind: "new" })
                out.push({ kind: p === at && where === "instead" ? "gone" : "old", n: p })
                if (p === at && where !== "before") for (let i = 0; i < Math.max(1, box.adding); ++i) out.push({ kind: "new" })
            }
            const first = out.findIndex((e) => e.kind === "new")
            if (out.length <= 9) return out
            let from = Math.max(0, Math.min(out.length - 9, first - 3))
            const cut = out.slice(from, from + 9)
            if (from > 0) cut[0] = { kind: "more" }
            if (from + 9 < out.length) cut[8] = { kind: "more" }
            return cut
        }
        Row {
            property bool upright: true        // (pages run left to right in the PDF itself)
            anchors.horizontalCenter: parent.horizontalCenter
            y: 10
            spacing: 4
            Repeater {
                model: parent.parent.strip
                Item {
                    required property var modelData
                    width: 20; height: 28
                    Rectangle {
                        visible: modelData.kind !== "more"
                        anchors.fill: parent
                        radius: box.c.mono ? 0 : 2
                        color: modelData.kind === "new" ? (box.c.mono ? "#000000" : box.c.accent) : "#FFFFFF"
                        opacity: modelData.kind === "gone" ? 0.45 : 1
                        border.width: 1
                        border.color: modelData.kind === "new" ? "transparent" : (box.c.mono ? "#000000" : Qt.rgba(0.06, 0.09, 0.16, 0.25))
                        Text {
                            visible: modelData.kind !== "new"
                            anchors.centerIn: parent
                            text: modelData.n || ""
                            color: box.c.mono ? "#000000" : "#64748B"; font.pixelSize: 9
                            font.strikeout: modelData.kind === "gone"
                        }
                        PathIcon {
                            visible: modelData.kind === "new"
                            anchors.centerIn: parent
                            size: 12; lineWidth: Icons.stroke(size); path: Icons.plus; color: "#FFFFFF"
                        }
                    }
                    Text {
                        visible: modelData.kind === "more"
                        anchors.centerIn: parent
                        text: "…"
                        color: box.c.muted; font.pixelSize: 14
                    }
                }
            }
        }
        Text {
            anchors.bottom: parent.bottom; anchors.bottomMargin: 10
            anchors.horizontalCenter: parent.horizontalCenter
            textFormat: Text.StyledText
            text: qsTr("%1 pages now → %2 after").arg(box.pages).arg("<b><font color=\"" + (box.c.mono ? "#000000" : box.c.accent) + "\">" + box.after + "</font></b>")
            color: box.c.muted; font.family: box.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Text {
        visible: box.win.forReader.signed === true
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("This PDF is signed. Adding pages means the signature no longer covers the whole file.")
        color: box.t.danger; font.family: box.t.font; font.pixelSize: Theme.fs(12)
    }
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("They go in as one change: one Undo in Zirah Reader takes them all out again.")
        color: box.c.muted; font.family: box.t.font; font.pixelSize: Theme.fs(11)
    }
    // One above the other: side by side they don't fit the panel in most languages
    PushButton {
        id: putIn
        width: parent.width
        primary: true
        fontSize: 14
        icon: Icons.check
        text: box.scan.saving ? qsTr("Putting them in…") : qsTr("Put them in")
        enabled: ScanSession.count > 0 && ScanSession.busy === "" && !box.scan.saving && Scanner.state !== "scanning"
        property string command: "save"
        onClicked: box.win.run(command)
        // (its key: Ctrl+S)
        HoverHandler { id: putInHover }
        HoverTip { target: putIn; hovered: putInHover.hovered; command: putIn.command; text: putIn.text }
    }
    PushButton {
        width: parent.width
        icon: Icons.plus
        text: qsTr("Or save a new PDF")
        enabled: !box.scan.saving
        onClicked: box.win.run("saveNew")      // (File › Save a New PDF Instead, listed only for Zirah Reader)
    }
}
