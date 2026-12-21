import QtQuick
import Zirah.Ui
import Zirah.Paint

// Filters: blur, sharpen, pixelate and grain, each shown on the person's own
// picture; its strength; nothing changes until Apply
Column {
    id: panel
    signal action(string id)             // a command of the window's list
    spacing: 12
    readonly property var s: PaintApp.settings
    readonly property string kind: s["filter.kind"] || "blur"
    readonly property var kinds: [{ id: "blur", label: qsTr("Blur") }, { id: "sharpen", label: qsTr("Sharpen") },
                                  { id: "pixelate", label: qsTr("Pixelate") }, { id: "grain", label: qsTr("Grain") }]
    readonly property var ranges: ({ blur: [1, 60], sharpen: [10, 300], pixelate: [2, 50], grain: [5, 100] })

    Column {
        spacing: 2
        width: parent.width
        Text {
            text: qsTr("Filters")
            color: Tokens.sideText; font.family: Tokens.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Text {
            width: parent.width
            elide: Text.ElideRight
            text: PaintApp.hasSelection ? qsTr("On the selection, in “%1”").arg(PaintApp.currentLayerName) : qsTr("On the layer “%1”").arg(PaintApp.currentLayerName)
            color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12)
        }
    }
    Grid {
        columns: 2
        columnSpacing: 8; rowSpacing: 8
        Repeater {
            model: panel.kinds
            delegate: Tile {
                id: ft
                required property var modelData
                width: (panel.width - 8) / 2; height: 92
                padding: 6
                label: modelData.label
                on: panel.kind === modelData.id
                onClicked: panel.action("filter:" + modelData.id)
                content: Image {
                    x: (ft.width - 12 - width) / 2
                    width: Math.min(96, ft.width - 12); height: width * 0.625
                    sourceSize: Qt.size(192, 120)
                    source: "image://paint/filter/" + ft.modelData.id + "/" + PaintApp.filterRev + "-" + (panel.s["filter." + ft.modelData.id] || 0)
                    cache: false
                    asynchronous: false
                }
            }
        }
    }
    PanelSlider {
        width: parent.width
        label: panel.kind === "pixelate" ? qsTr("Block size") : qsTr("Strength")
        from: panel.ranges[panel.kind][0]; to: panel.ranges[panel.kind][1]
        value: panel.s["filter." + panel.kind] || 0
        valueText: panel.kind === "pixelate" || panel.kind === "blur" ? qsTr("%1 px").arg(value) : qsTr("%1%").arg(value)
        onMoved: (v) => PaintApp.setFilterStrength(Math.round(v))
    }
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: (panel.kind, PaintApp.hasSelection, PaintApp.filterNote())
        color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12); lineHeight: 1.2
    }
    Row {
        width: parent.width
        spacing: 8
        PushButton {
            width: (parent.width - 8) / 2; height: 32; fontSize: 12
            property string command: "cancelFilter"
            text: qsTr("Cancel")
            enabled: PaintApp.filterPending
            onClicked: panel.action(command)
        }
        PushButton {
            width: (parent.width - 8) / 2; height: 32; fontSize: 12
            primary: true
            property string command: "applyFilter"
            text: qsTr("Apply")
            onClicked: panel.action(command)
        }
    }
}
