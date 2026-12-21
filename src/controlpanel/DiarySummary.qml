import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint
import "DiaryLook.js" as Look
import "NetFormat.js" as F

// Security Center's way to the Diary: what stands out, or how much the apps in
// lockers did this week, with the same five signs as its page.
Rectangle {
    id: sum
    signal opened()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var week: Diary.week
    readonly property var apps: (week.apps || []).filter((a) => a.total && a.total.minutes + a.total.files + a.total.sites > 0)
    readonly property var odd: (week.unusual || [])[0] || null
    readonly property string line: odd && odd.kind === "crashes" ? Say.digits(odd.update ? qsTr("%1 closed by itself %n times since its update", "", odd.n).arg(odd.name) : qsTr("%1 closed by itself %n times", "", odd.n).arg(odd.name))
                                 : odd && odd.kind === "files" ? Say.digits(qsTr("%1 opened far more files than before", "").arg(odd.name))
                                 : odd ? qsTr("%1 reached far more sites than before").arg(odd.name)
                                 : apps.length > 0 ? Say.digits(qsTr("What %n apps did in their lockers this week", "", apps.length))
                                 : qsTr("What every app did in its locker, and a way back to an earlier day")
    implicitHeight: Math.max(64, texts.implicitHeight + 26)
    radius: c.radius
    color: mouse.containsMouse && !c.mono ? Paint.mix(c.card, c.accent, Paint.isDark(c) ? 0.1 : 0.05) : c.card
    border.width: 1
    border.color: mouse.containsMouse && !c.mono ? Paint.alpha(c.accent, 0.45) : c.cardBorder
    activeFocusOnTab: true
    Keys.onReturnPressed: opened()
    Keys.onSpacePressed: opened()
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Diary") + ". " + line
    onVisibleChanged: if (visible) Diary.refresh()
    Component.onCompleted: Diary.refresh()
    Rectangle {
        id: mark
        x: 13; anchors.verticalCenter: parent.verticalCenter
        width: 38; height: 38; radius: sum.c.square ? 0 : 10
        color: sum.c.mono ? sum.c.bg : Paint.alpha(sum.c.accent, 0.13)
        border.width: sum.c.mono ? 1.5 : 0; border.color: sum.c.text
        PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 1.9; path: Look.icons.book; color: sum.c.mono ? sum.c.text : sum.c.accent }
    }
    Column {
        id: texts
        anchors.left: mark.right; anchors.leftMargin: 13
        anchors.right: signs.left; anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Diary"); color: sum.c.text; font.family: sum.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
        Text { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: sum.line; color: sum.odd ? AiPaint.tones(sum.t, sum.c).warn.ink : sum.c.muted; font.family: sum.t.font; font.pixelSize: Theme.fs(12) }
    }
    // The week as a small picture: a dot for each app that was used that day
    Row {
        id: signs
        anchors.right: chevron.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
        spacing: 4
        Repeater {
            model: sum.apps.length > 0 ? sum.week.days || [] : []
            delegate: Column {
                id: oneDay
                required property string modelData
                required property int index
                readonly property int n: sum.apps.filter((a) => a.days[index] && a.days[index].minutes + a.days[index].files + a.days[index].sites > 0).length
                readonly property bool hot: sum.apps.some((a) => a.days[index] && a.days[index].hot === true)
                width: 10
                spacing: 2
                Repeater {
                    model: 4
                    delegate: Rectangle {
                        required property int index
                        readonly property bool on: 4 - index <= Math.min(4, oneDay.n)
                        width: 10; height: 6; radius: sum.c.square ? 0 : 2
                        color: !on ? (sum.c.mono ? sum.c.bg : Paint.alpha(sum.c.text, 0.08)) : sum.c.mono ? sum.c.text : oneDay.hot ? AiPaint.tones(sum.t, sum.c).warn.fill : oneDay.index === 6 ? sum.c.accent : Paint.alpha(sum.c.accent, 0.42)
                        border.width: sum.c.mono ? 1 : 0; border.color: sum.c.text
                    }
                }
            }
        }
    }
    PathIcon { id: chevron; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; path: F.icons.chevron; color: sum.c.muted }
    Rectangle { visible: sum.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: sum.radius + 3; color: "transparent"; border.width: 2; border.color: sum.c.accent }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sum.opened() }
}
