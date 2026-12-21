import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F

// Security Center's way to Just this once: how often it was used this week,
// as a sentence and as a small chart, and how many are open now.
Rectangle {
    id: sum
    signal opened()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property int n: Once.weekTotal
    readonly property string line: n > 0 && Once.weekKept === 0 ? (n === 1 ? qsTr("Once this week, nothing left behind") : qsTr("%n times this week, nothing left behind", "", n))
                                 : n > 0 ? (n === 1 ? qsTr("Once this week") : qsTr("%n times this week", "", n)) + " · "
                                           + (Once.weekKept === 1 ? qsTr("1 file kept") : qsTr("%n files kept", "", Once.weekKept))
                                 : Once.diary.length > 0 ? qsTr("Not used this week")
                                 : qsTr("Right-click any file: it opens in a locker that’s thrown away when it closes")
    implicitHeight: Math.max(64, texts.implicitHeight + 26)
    radius: c.radius
    color: mouse.containsMouse && !c.mono ? Paint.mix(c.card, c.accent, Paint.isDark(c) ? 0.1 : 0.05) : c.card
    border.width: 1
    border.color: mouse.containsMouse && !c.mono ? Paint.alpha(c.accent, 0.45) : c.cardBorder
    activeFocusOnTab: true
    Keys.onReturnPressed: opened()
    Keys.onSpacePressed: opened()
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Just this once") + ". " + line
    OnceMark { id: mark; x: 13; anchors.verticalCenter: parent.verticalCenter }
    Column {
        id: texts
        anchors.left: mark.right; anchors.leftMargin: 13
        anchors.right: nowPill.visible ? nowPill.left : bars.left; anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Just this once"); color: sum.c.text; font.family: sum.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
        Text { width: parent.width; wrapMode: Text.Wrap; text: sum.line; color: sum.c.muted; font.family: sum.t.font; font.pixelSize: Theme.fs(12) }
    }
    NetPill {
        id: nowPill
        visible: Once.running.length > 0
        anchors.right: bars.left; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
        text: Once.running.length === 1 ? qsTr("1 open now") : qsTr("%n open now", "", Once.running.length)
    }
    OnceWeek { id: bars; small: true; anchors.right: chevron.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; width: 94; height: 34 }
    PathIcon { id: chevron; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; path: F.icons.chevron; color: sum.c.muted }
    Rectangle { visible: sum.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: sum.radius + 3; color: "transparent"; border.width: 2; border.color: sum.c.accent }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sum.opened() }
}
