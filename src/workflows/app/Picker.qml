import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// A wire let go in empty space (canvas step "Connecting"): only the actions
// that take what it carries, grouped by the app that offers them.
Rectangle {
    id: picker
    property string kind: "files"
    signal chosen(string action)
    signal closed()
    property string find: ""
    readonly property var fits: Workflows.editor.actionsTaking(kind)
    readonly property var t: Theme.t
    width: 336
    height: col.height + 22
    radius: Tokens.square ? 0 : (Theme.t.popRadius || 10)
    color: Tokens.sheet
    border.width: Tokens.mono ? 2 : 1
    border.color: Tokens.mono ? Tokens.ink : Theme.t.popBorder
    z: 50
    Rectangle {
        visible: !Tokens.mono && !Tokens.classic
        z: -1; x: 0; y: 6; width: parent.width; height: parent.height; radius: parent.radius
        color: Tokens.dark ? Qt.rgba(0, 0, 0, 0.45) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.14)
    }
    Column {
        id: col
        x: 11; y: 10; width: parent.width - 22
        spacing: 6
        Row {
            width: parent.width
            spacing: 7
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: Tokens.square ? 0 : 5; color: Tokens.kind(picker.kind) }
            Text { anchors.verticalCenter: parent.verticalCenter; text: picker.kind === "files" ? qsTr("Takes any file") : qsTr("Takes %1").arg(Tokens.kindName(picker.kind).toLowerCase()); color: Theme.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: picker.t.font }
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("%1 actions").arg(picker.fits.length); color: Theme.c.muted; font.pixelSize: Theme.fs(11); font.family: picker.t.font }
        }
        Field {
            width: parent.width
            placeholder: qsTr("Type to find")
            onEdited: picker.find = text.toLowerCase()
            Component.onCompleted: input.forceActiveFocus()
        }
        Repeater {
            model: Workflows.catalog
            delegate: Column {
                id: g
                required property var modelData
                readonly property var shown: picker.fits.filter((a) => a.group === modelData.id && (picker.find === "" || a.title.toLowerCase().indexOf(picker.find) >= 0))
                visible: shown.length > 0
                width: col.width
                spacing: 4
                Row {
                    spacing: 5
                    FxIcon { visible: g.modelData.fx !== ""; iconId: g.modelData.fx; size: 16 }
                    Text { text: g.modelData.name; color: Theme.c.muted; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.family: picker.t.font }
                }
                Flow {
                    width: parent.width
                    spacing: 4
                    Repeater {
                        model: g.shown
                        delegate: Rectangle {
                            required property var modelData
                            width: label.implicitWidth + 16; height: 24
                            radius: Tokens.square ? 0 : 6
                            color: hover.containsMouse ? (Tokens.mono ? Tokens.ink : Theme.c.selBg || Tokens.soft("none")) : Tokens.node
                            border.width: 1
                            border.color: modelData.advanced ? Tokens.stripeA : hover.containsMouse ? (Tokens.mono ? Tokens.ink : picker.t.accent) : Tokens.line
                            Text { id: label; anchors.centerIn: parent; text: modelData.title; color: hover.containsMouse && Tokens.mono ? Tokens.paper : Theme.c.text; font.pixelSize: Theme.fs(11.5); font.family: picker.t.font }
                            MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: picker.chosen(parent.modelData.id) }
                        }
                    }
                }
            }
        }
    }
}
