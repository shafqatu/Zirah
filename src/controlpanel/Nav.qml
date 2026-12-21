import QtQuick
import Zirah.Ui
import "Items.js" as Items

// The sidebar beside a page: every item in its group, the current one
// selected. Tools that open their own window say so. (The grid and Back are
// on the title bar: Main.qml.)
Item {
    id: nav
    property string current: ""
    property real radius: 0
    property bool floating: false        // inside a Panel, which paints the sidebar
    signal opened(string id)
    readonly property var t: Theme.t
    readonly property bool solid: Theme.level === "Basic"

    // Background, rounded at the bottom left only
    Item {
        anchors.fill: parent
        clip: true
        visible: !nav.floating
        Rectangle {
            id: fill
            y: -nav.radius - 1
            width: parent.width + nav.radius + 1; height: parent.height + nav.radius + 1
            radius: nav.radius
            readonly property color flat: nav.solid ? nav.t.sideSolid : nav.t.sideBg
            gradient: Gradient {
                GradientStop { position: 0; color: nav.t.sideGrad.length === 2 ? nav.t.sideGrad[0] : fill.flat }
                GradientStop { position: 1; color: nav.t.sideGrad.length === 2 ? nav.t.sideGrad[1] : fill.flat }
            }
            Rectangle {
                visible: nav.t.sideGloss && !nav.solid
                anchors.fill: parent; radius: parent.radius
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.30) }
                    GradientStop { position: 0.46; color: Qt.rgba(1, 1, 1, 0.10) }
                    GradientStop { position: 0.54; color: Qt.rgba(1, 1, 1, 0.02) }
                    GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.10) }
                }
            }
        }
    }
    Rectangle { visible: !nav.floating; anchors.right: parent.right; width: nav.t.sideBorderWidth; height: parent.height; color: nav.t.sideBorder }

    component NavRow: Rectangle {
        id: row
        property bool on: false
        property string label: ""
        property bool bold: false
        property bool external: false
        property bool fresh: false          // a new page: a small "New" beside it
        default property alias icon: iconSlot.data
        signal activated()
        width: parent ? parent.width : 0
        height: Math.max(30, text.implicitHeight + 8)
        radius: nav.t.appRadius > 0 ? 7 : 0
        readonly property color flat: on ? nav.t.selBg : (mouse.containsMouse || activeFocus ? nav.t.sideHover : "transparent")
        gradient: Gradient {
            GradientStop { position: 0; color: row.on && nav.t.selGrad.length === 2 ? nav.t.selGrad[0] : row.flat }
            GradientStop { position: 1; color: row.on && nav.t.selGrad.length === 2 ? nav.t.selGrad[1] : row.flat }
        }
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: label
        Keys.onReturnPressed: activated()
        Keys.onSpacePressed: activated()
        Item { id: iconSlot; x: 8; anchors.verticalCenter: parent.verticalCenter; width: 22; height: 22 }
        Text {
            id: text
            x: 39; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (row.external ? 24 : row.fresh ? newTag.width + 12 : 6)
            elide: Text.ElideRight
            text: row.label
            color: row.on ? nav.t.selText : nav.t.sideText
            font.family: nav.t.font; font.pixelSize: Theme.fs(13); font.weight: row.bold ? Font.DemiBold : Font.Normal
        }
        PathIcon {
            visible: row.external
            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
            size: 11; lineWidth: 2.4
            path: "M7 17L17 7 M9 7h8v8"
            color: nav.t.sideText
        }
        Rectangle {
            id: newTag
            visible: row.fresh
            anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
            width: newText.implicitWidth + 10; height: 16
            radius: nav.t.appRadius > 0 ? 8 : 0
            color: nav.t.style === "mono" ? "#000000" : Qt.rgba(0.05, 0.65, 0.91, 0.18)
            Text { id: newText; anchors.centerIn: parent; text: qsTr("New"); color: nav.t.style === "mono" ? "#FFFFFF" : nav.t.sideText; font.family: nav.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold }
        }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: row.activated() }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.rightMargin: nav.t.sideBorderWidth
        clip: true
        contentHeight: column.height + 24
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
            }
        }
        Column {
            id: column
            x: 8; y: 10
            width: parent.width - 16
            spacing: 1
            Repeater {
                model: Items.groups
                delegate: Column {
                    id: group
                    required property string modelData
                    required property int index
                    width: column.width
                    spacing: 1
                    Text {
                        leftPadding: 8; topPadding: group.index === 0 ? 4 : 12; bottomPadding: 4
                        text: Items.groupName(group.modelData)
                        color: nav.t.sideMuted
                        font.family: nav.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    Repeater {
                        model: Items.items.filter(it => it.group === group.modelData)
                        delegate: NavRow {
                            id: entry
                            required property var modelData
                            label: modelData.label
                            on: modelData.id === nav.current
                            external: !!modelData.app
                            fresh: modelData.isNew === true
                            onActivated: nav.opened(modelData.id)
                            Tile { item: entry.modelData; size: 22 }
                        }
                    }
                }
            }
        }
    }
    ScrollBar {
        flickable: flick
        anchors.right: parent.right; anchors.rightMargin: 3
        y: 2; height: parent.height - 4
    }
}
