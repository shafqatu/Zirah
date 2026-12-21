import QtQuick
import Zirah.Ui
import Zirah.Shell

// A short menu in a top-bar panel, in the power menu's look (PowerMenu.qml):
// the top bar's right click (BarMenu.qml), the bell's (BellMenu.qml), a
// notification's "⋯" (NotifyMenu.qml). Rows:
//   { label, d (a line icon), hint, sub (a second line), act, gap (a line before),
//     radio (true: a choice, with checked), toggle (true: a switch, with checked),
//     heading (true: a small title, no click), enabled }
// Up and Down move, Enter picks, Esc closes (Popup.qml).
Item {
    id: menu
    property var rows: []
    property int menuWidth: 280
    readonly property var t: Theme.t
    readonly property bool square: t.popRadius === 0
    readonly property bool mono: t.style === "mono"
    width: menuWidth
    height: col.implicitHeight + 12
    focus: true
    property int current: -1
    function pickable(i) { const r = rows[i]; return r && !r.heading && r.enabled !== false }
    function step(by) {
        for (let n = 0, i = current; n < rows.length; ++n) {
            i = (i + by + rows.length) % rows.length
            if (pickable(i)) { current = i; return }
        }
    }
    Keys.onDownPressed: step(1)
    Keys.onUpPressed: step(-1)
    Keys.onReturnPressed: if (pickable(current)) rows[current].act()
    Keys.onEnterPressed: if (pickable(current)) rows[current].act()
    Keys.onSpacePressed: if (pickable(current)) rows[current].act()
    onRowsChanged: current = -1

    Column {
        id: col
        x: 6; y: 6
        width: parent.width - 12
        spacing: 1
        Repeater {
            model: menu.rows
            delegate: Column {
                id: row
                required property var modelData
                required property int index
                readonly property var r: modelData
                width: col.width
                Rectangle { visible: row.r.gap === true; width: parent.width - 8; x: 4; height: 1; color: menu.t.divider }
                Item { visible: row.r.gap === true; width: 1; height: 4 }
                Text {
                    visible: row.r.heading === true
                    leftPadding: 10; topPadding: 4; bottomPadding: 4
                    width: parent.width
                    text: row.r.label
                    color: menu.t.muted
                    font.family: menu.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Rectangle {
                    id: rowBg
                    visible: row.r.heading !== true
                    width: parent.width
                    height: Math.max(32, lines.implicitHeight + 12)
                    radius: menu.square ? 0 : 6
                    readonly property bool lit: (mouse.containsMouse || menu.current === row.index) && row.r.enabled !== false
                    readonly property color ink: lit && menu.mono ? menu.t.popSolid : menu.t.text
                    color: lit ? (menu.mono ? menu.t.text : menu.t.hover) : "transparent"
                    opacity: row.r.enabled === false ? 0.45 : 1
                    Accessible.role: row.r.radio ? Accessible.RadioButton : row.r.toggle ? Accessible.CheckBox : Accessible.MenuItem
                    Accessible.name: row.r.label
                    Accessible.checkable: row.r.radio === true || row.r.toggle === true
                    Accessible.checked: row.r.checked === true
                    // A choice: a round mark, filled when it's the one
                    Rectangle {
                        id: mark
                        visible: row.r.radio === true
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: 16; height: 16
                        radius: menu.square ? 2 : 8
                        color: "transparent"
                        border.width: 1.5
                        border.color: rowBg.ink
                        Rectangle {
                            visible: row.r.checked === true
                            anchors.centerIn: parent
                            width: 8; height: 8
                            radius: menu.square ? 1 : 4
                            color: menu.mono ? rowBg.ink : (rowBg.lit ? menu.t.text : Theme.c.accent)
                        }
                    }
                    PathIcon {
                        id: icon
                        visible: row.r.radio !== true && (row.r.d || "") !== ""
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        size: 17
                        color: rowBg.ink
                        path: row.r.d || ""
                    }
                    Column {
                        id: lines
                        x: 10 + ((row.r.radio === true || (row.r.d || "") !== "") ? 28 : 0)
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - (sw.visible ? sw.width + 16 : 0) - (hint.visible ? hint.implicitWidth + 16 : 8)
                        spacing: 1
                        Text {
                            width: parent.width
                            text: row.r.label
                            color: rowBg.ink
                            font.family: menu.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                            wrapMode: Text.Wrap
                        }
                        Text {
                            visible: (row.r.sub || "") !== ""
                            width: parent.width
                            text: row.r.sub || ""
                            color: rowBg.lit && menu.mono ? menu.t.popSolid : menu.t.muted
                            font.family: menu.t.font; font.pixelSize: Theme.fs(11.5)
                            wrapMode: Text.Wrap
                        }
                    }
                    Text {
                        id: hint
                        visible: (row.r.hint || "") !== ""
                        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        text: row.r.hint || ""
                        color: rowBg.lit && menu.mono ? menu.t.popSolid : menu.t.muted
                        opacity: 0.85
                        font.family: menu.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Toggle {
                        id: sw
                        visible: row.r.toggle === true
                        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        name: row.r.label
                        checked: row.r.checked === true
                        onToggled: row.r.act()
                    }
                    MouseArea {
                        id: mouse
                        // Over the gaps between rows too, so no click falls between
                        anchors.fill: parent
                        anchors.topMargin: -1; anchors.bottomMargin: -1
                        hoverEnabled: true
                        enabled: row.r.enabled !== false
                        // (a switch takes its own click)
                        anchors.rightMargin: sw.visible ? sw.width + 12 : 0
                        onClicked: row.r.act()
                    }
                }
            }
        }
    }
}
