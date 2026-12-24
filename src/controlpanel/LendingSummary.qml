import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "LendWords.js" as W

// Security Center's way to Lending (src/lend): the last time this computer was
// lent, as a line and its lane, or that it's lent now.
Rectangle {
    id: sum
    signal opened()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var brass: Paint.hue(W.brass, t, c)
    readonly property var last: Lend.history.length > 0 ? Lend.history[0] : null
    readonly property bool now: Lend.active
    readonly property string line: sum.now ? qsTr("Lent to %1 now").arg(Lend.name)
                                 : sum.last ? qsTr("Last lent to %1").arg(sum.last.name || "") + " · " + W.line(sum.last)
                                 : qsTr("Lend this computer to someone for a while, walled off from your things")
    implicitHeight: Math.max(64, texts.implicitHeight + 26)
    radius: c.radius
    color: mouse.containsMouse && !c.mono ? Paint.mix(c.card, c.accent, Paint.isDark(c) ? 0.1 : 0.05) : c.card
    border.width: 1
    border.color: mouse.containsMouse && !c.mono ? Paint.alpha(c.accent, 0.45) : c.cardBorder
    activeFocusOnTab: true
    Keys.onReturnPressed: opened()
    Keys.onSpacePressed: opened()
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Lending") + ". " + line
    Accessible.onPressAction: opened()
    Component.onCompleted: Lend.refreshHistory()
    Rectangle {
        id: mark
        x: 13; anchors.verticalCenter: parent.verticalCenter
        width: 38; height: 38; radius: sum.c.square ? 0 : 10
        color: sum.c.mono ? sum.c.bg : sum.brass.soft
        border.width: sum.c.mono ? 1.5 : 0; border.color: sum.c.text
        PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2.1; path: W.icons.key; color: sum.brass.ink }
    }
    Column {
        id: texts
        anchors { left: mark.right; leftMargin: 13; right: bar.visible ? bar.left : chevron.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Lending"); color: sum.c.text; font.family: sum.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
        Text { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: sum.line; color: sum.now ? sum.brass.ink : sum.c.muted; font.family: sum.t.font; font.pixelSize: Theme.fs(12); font.weight: sum.now ? Font.DemiBold : Font.Normal }
    }
    LendingLane {
        id: bar
        visible: !sum.now && !!sum.last && parts.length > 0
        anchors { right: chevron.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
        width: 94
        head: sum.last || ({})
    }
    PathIcon { id: chevron; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; path: W.icons.chevron; color: sum.c.muted }
    Rectangle { visible: sum.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: sum.radius + 3; color: "transparent"; border.width: 2; border.color: sum.c.accent }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sum.opened() }
}
