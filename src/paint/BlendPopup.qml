import QtQuick
import Zirah.Ui
import Zirah.Paint

// How the chosen layer mixes with those below: each blend mode shown as a
// sun laid on a dusk sky in that mode, and what it's good for
PopCard {
    id: pop
    signal closed()
    width: 318
    readonly property var modes: PaintApp.blendModes()
    readonly property var target: PaintApp.layers.find((l) => l.current) || null
    readonly property string currentId: target ? target.blend : "normal"
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Blend mode")

    Column {
        width: pop.innerWidth
        spacing: 10
        Text {
            width: parent.width
            elide: Text.ElideRight
            text: qsTr("How “%1” mixes with the layers below").arg(pop.target ? pop.target.name : "")
            color: Tokens.popText; font.family: Tokens.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Grid {
            columns: 4
            columnSpacing: 8; rowSpacing: 8
            Repeater {
                model: pop.modes
                delegate: Tile {
                    id: mt
                    required property var modelData
                    width: (pop.innerWidth - 24) / 4; height: 68
                    padding: 5
                    labelSize: 10.5
                    label: modelData.name
                    on: pop.currentId === modelData.id
                    onClicked: if (pop.target) PaintApp.setLayerBlend(pop.target.index, modelData.id)
                    content: Image {
                        x: (mt.width - 10 - 58) / 2
                        width: 58; height: 40
                        sourceSize: Qt.size(116, 80)
                        source: "image://paint/blend/" + mt.modelData.id + (Tokens.square ? "/square" : "")
                    }
                }
            }
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: (pop.modes.find((m) => m.id === pop.currentId) || { note: "" }).note
            color: Tokens.popMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12); lineHeight: 1.2
        }
    }
    Keys.onEscapePressed: closed()
}
