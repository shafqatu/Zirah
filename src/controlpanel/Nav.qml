import QtQuick
import Zirah.Ui
import "Items.js" as Items

// The sidebar beside a page: every item in its group, the current one
// selected. Tools that open their own window say so. (The grid and Back are
// on the title bar: Main.qml.) Up and Down go from row to row.
Item {
    id: nav
    property string current: ""
    property real radius: 0
    property bool floating: false        // inside a Panel, which paints the sidebar
    signal opened(string id)
    property bool byKeys: false          // the last row opened was opened from the keyboard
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
        property string mark: ""            // what's on now, in amber beside it (Remote access: "On")
        default property alias icon: iconSlot.data
        readonly property bool navRow: true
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
        Accessible.name: mark ? label + ", " + mark : label
        Keys.onReturnPressed: { nav.byKeys = true; activated() }
        Keys.onSpacePressed: { nav.byKeys = true; activated() }
        Keys.onUpPressed: nav.step(row, -1)
        Keys.onDownPressed: nav.step(row, 1)
        onActiveFocusChanged: if (activeFocus) nav.reveal(row)
        Item { id: iconSlot; x: 8; anchors.verticalCenter: parent.verticalCenter; width: 22; height: 22 }
        Text {
            id: text
            x: 39; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (row.external ? 24 : row.mark ? stateTag.width + 12 : row.fresh ? newTag.width + 12 : 6)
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
        Row {
            id: stateTag
            visible: row.mark !== ""
            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            // (the words in the row's own colour on the picked row, which amber may not stand out on)
            readonly property color tone: nav.t.style === "mono" ? (row.on ? nav.t.selText : nav.t.sideText) : Theme.c.warn
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: nav.t.appRadius > 0 ? 3.5 : 0; color: stateTag.tone }
            Text { anchors.verticalCenter: parent.verticalCenter; text: row.mark; color: row.on ? nav.t.selText : stateTag.tone; font.family: nav.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
        }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: { nav.byKeys = false; row.activated() } }
    }

    // The rows from the top, for the arrows
    function rows() {
        const out = []
        for (const group of column.children)
            for (const r of group.children) if (r.navRow === true) out.push(r)
        return out
    }
    function step(row, by) {
        const all = rows()
        const next = all[all.indexOf(row) + by]
        if (next) next.forceActiveFocus(Qt.TabFocusReason)
    }
    // The keyboard on the page open now (the first row on none)
    function focusCurrent() {
        const all = rows()
        const pick = all.find(r => r.on) || all[0]
        if (pick) pick.forceActiveFocus(Qt.TabFocusReason)
    }
    // Scrolled so the row with the keyboard shows
    function reveal(row) {
        const top = column.y + row.mapToItem(column, 0, 0).y
        if (top - 8 < flick.contentY) flick.contentY = Math.max(0, top - 8)
        else if (top + row.height + 8 > flick.contentY + flick.height)
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, top + row.height + 8 - flick.height))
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
                            mark: modelData.id === "remote" && RemoteMark.on ? qsTr("On") : ""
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
