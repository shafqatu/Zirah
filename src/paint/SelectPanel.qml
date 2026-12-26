import QtQuick
import Zirah.Ui
import Zirah.Paint
import "PaintIcons.js" as Icons

// Select: the four ways, tolerance and the soft edge, touching areas only or
// the same colour anywhere, and what's selected now
Column {
    id: panel
    property string tool: "wand"
    signal chosen(string id)
    spacing: 12
    readonly property var s: PaintApp.settings
    readonly property bool byColour: tool === "wand" || tool === "samecolour"

    Text {
        text: qsTr("Select")
        color: Tokens.sideText; font.family: Tokens.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Row {
        spacing: 6
        Repeater {
            model: [{ id: "rect", label: qsTr("Rectangle"), path: Icons.rect }, { id: "lasso", label: qsTr("Lasso"), path: Icons.lasso },
                    { id: "wand", label: qsTr("Magic wand"), path: Icons.wand }, { id: "samecolour", label: qsTr("Same colour"), path: Icons.sameColour }]
            delegate: Tile {
                id: way
                required property var modelData
                width: (panel.width - 18) / 4; height: 58
                padding: 1
                showLabel: false
                label: modelData.label
                command: modelData.id !== "samecolour" ? "tool:" + modelData.id : ""    // (its key: M, L, W)
                on: panel.tool === modelData.id
                onClicked: panel.chosen(modelData.id)
                content: Column {
                    width: way.width - 2
                    y: Math.max(1, (way.height - 2 - implicitHeight) / 2)
                    spacing: 3
                    PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 19; lineWidth: 1.8; path: way.modelData.path; color: way.nameColor }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: way.modelData.label
                        color: way.nameColor
                        font.family: Tokens.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                        lineHeight: 0.9
                    }
                }
            }
        }
    }
    PanelSlider {
        width: parent.width
        enabled: panel.byColour
        label: qsTr("Tolerance")
        value: panel.s["select.tolerance"] || 0
        valueText: String(panel.s["select.tolerance"] || 0)
        note: qsTr("Higher takes in colours further from the one you clicked")
        onMoved: (v) => PaintApp.set("select.tolerance", Math.round(v))
    }
    PanelSlider {
        width: parent.width
        label: qsTr("Soft edge")
        from: 0; to: 25
        value: panel.s["select.feather"] || 0
        valueText: qsTr("%1 px").arg(panel.s["select.feather"] || 0)
        note: qsTr("Blends changes into what's around them")
        onMoved: (v) => PaintApp.set("select.feather", Math.round(v))
    }
    Column {
        width: parent.width
        spacing: 6
        Rectangle { width: parent.width; height: 1; color: Tokens.line }
        Item {
            width: parent.width; height: 34
            opacity: panel.byColour ? 1 : 0.45
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 50
                spacing: 1
                Text { text: qsTr("Only touching areas"); color: Tokens.sideText; font.family: Tokens.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { text: qsTr("Off: the same colour anywhere"); color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(11) }
            }
            PanelSwitch {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Only touching areas")
                checked: panel.tool !== "samecolour"
                onToggled: (on) => { PaintApp.set("select.touching", on); if (panel.byColour) panel.chosen(on ? "wand" : "samecolour") }
            }
        }
    }
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: (PaintApp.hasSelection, PaintApp.selectionBounds, panel.s["select.feather"], PaintApp.selectionNote())
        color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12); lineHeight: 1.2
    }
}
