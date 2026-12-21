import QtQuick
import Zirah.Ui
import Zirah.Files

// Open With: the apps that say they open this kind of file (the one it
// opens in now first, marked), and "Always open … with this app", which
// makes the choice the default (~/.config/mimeapps.list).
Item {
    id: dialog
    anchors.fill: parent
    visible: false
    z: 110
    property string path: ""
    property var info: ({})
    property int chosen: 0
    property bool always: false
    signal closed()
    signal message(string text)
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property var apps: info.apps || []

    function ask(p) {
        path = p
        info = FileOps.appsFor(p)
        chosen = 0
        always = false
        if (apps.length === 0) { message(qsTr("No app here opens this kind of file.")); return }
        visible = true
        card.forceActiveFocus()
    }
    function close() { visible = false; closed() }
    function go() {
        const a = apps[chosen]
        if (!a) return
        const why = FileOps.openWith(path, a.id, always)
        close()
        if (why) message(why)
        else if (always) message(qsTr("%1 opens these now.").arg(a.name))
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: dialog.close() }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: 420
        height: col.implicitHeight + 40
        focus: true
        Keys.onEscapePressed: dialog.close()
        Keys.onReturnPressed: dialog.go()
        Keys.onUpPressed: dialog.chosen = Math.max(0, dialog.chosen - 1)
        Keys.onDownPressed: dialog.chosen = Math.min(dialog.apps.length - 1, dialog.chosen + 1)
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        MouseArea { anchors.fill: parent }

        Column {
            id: col
            x: 20; y: 20
            width: parent.width - 40
            spacing: 12
            Column {
                width: parent.width
                spacing: 3
                Text {
                    id: title
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: qsTr("Open “%1” with").arg(dialog.path.split("/").pop())
                    color: dialog.t.text
                    font.family: dialog.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                }
                Text {
                    text: dialog.info.kind || ""
                    color: dialog.t.muted
                    font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            ListView {
                id: list
                width: parent.width
                height: Math.min(contentHeight, 300)
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: dialog.apps
                spacing: 2
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool lit: dialog.chosen === index
                    width: list.width; height: 44
                    radius: dialog.square ? 0 : 8
                    color: lit ? (dialog.mono ? dialog.t.text : dialog.t.cSelBg) : (rowMouse.containsMouse ? dialog.t.hover : "transparent")
                    readonly property color ink: lit ? (dialog.mono ? dialog.t.popSolid : dialog.t.cSelText) : dialog.t.text
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.name
                    Accessible.checked: lit
                    AppIcon {
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        size: 30
                        appId: row.modelData.id
                        icon: row.modelData.icon
                    }
                    Text {
                        x: 48; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 12
                        elide: Text.ElideRight
                        text: row.modelData.name + (row.modelData.isDefault ? "  ·  " + qsTr("opens these now") : "")
                        color: row.ink
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(13); font.weight: row.lit ? Font.DemiBold : Font.Normal
                    }
                    MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; onClicked: dialog.chosen = row.index; onDoubleClicked: { dialog.chosen = row.index; dialog.go() } }
                }
            }
            // Always: makes it the default for this kind of file
            Row {
                spacing: 8
                Toggle { id: alwaysToggle; anchors.verticalCenter: parent.verticalCenter; checked: dialog.always; onToggled: (on) => dialog.always = on }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: col.width - alwaysToggle.width - 8
                    wrapMode: Text.Wrap
                    text: qsTr("Always open %1 with this app").arg((dialog.info.kind || qsTr("these")).toLowerCase())
                    color: dialog.t.text
                    font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
                    MouseArea { anchors.fill: parent; onClicked: dialog.always = !dialog.always }
                }
            }
            Item {
                width: parent.width; height: buttons.height
                Row {
                    id: buttons
                    anchors.right: parent.right
                    spacing: 8
                    FButton { text: qsTr("Cancel"); onClicked: dialog.close() }
                    FButton { text: qsTr("Open"); primary: true; onClicked: dialog.go() }
                }
            }
        }
    }
}
