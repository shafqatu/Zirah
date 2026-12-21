import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F

// Security Center's way to Viruses: the last check in a line, and what's
// locked away.
Rectangle {
    id: sum
    signal opened()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var last: Viruses.checks.length ? Viruses.checks[0] : null
    readonly property string line: last ? qsTr("Last check: %1 · %2").arg(last.name).arg(last.result)
                                 : Viruses.here ? qsTr("No check yet. Right-click a file, a folder or a stick in Files")
                                 : qsTr("Not on guard all the time: compares a file, a folder or a stick with a list when you ask")
    implicitHeight: Math.max(64, texts.implicitHeight + 26)
    radius: c.radius
    color: mouse.containsMouse && !c.mono ? Paint.mix(c.card, c.accent, Paint.isDark(c) ? 0.1 : 0.05) : c.card
    border.width: 1
    border.color: mouse.containsMouse && !c.mono ? Paint.alpha(c.accent, 0.45) : c.cardBorder
    activeFocusOnTab: true
    Keys.onReturnPressed: opened()
    Keys.onSpacePressed: opened()
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Viruses") + ". " + line
    Accessible.onPressAction: opened()
    IconBox { id: mark; x: 13; anchors.verticalCenter: parent.verticalCenter; size: 38; path: VirusLook.icons.bug; hue: VirusLook.violet }
    Column {
        id: texts
        anchors { left: mark.right; leftMargin: 13; right: pill.visible ? pill.left : chevron.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Viruses"); color: sum.c.text; font.family: sum.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; textFormat: Text.PlainText; text: sum.line; color: sum.c.muted; font.family: sum.t.font; font.pixelSize: Theme.fs(12) }
    }
    NetPill { id: pill; visible: Viruses.away.length > 0; anchors.right: chevron.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: qsTr("%1 locked away").arg(Viruses.away.length) }
    PathIcon { id: chevron; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; path: F.icons.chevron; color: sum.c.muted }
    Rectangle { visible: sum.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: sum.radius + 3; color: "transparent"; border.width: 2; border.color: sum.c.accent }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sum.opened() }
}
