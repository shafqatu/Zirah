import QtQuick
import Zirah.Ui

// One thing worth a look, at the top of a report: what it is, "It's fine",
// and the way to it.
Rectangle {
    id: strip
    required property var it
    signal fine()
    signal look()
    radius: WeekLook.cardR
    color: WeekLook.oddSoft
    border.width: 1; border.color: WeekLook.oddLine
    implicitHeight: Math.max(52, words.implicitHeight + 16)
    AppPic { id: app; visible: (strip.it.key || "") !== ""; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 34; key: strip.it.key || ""; icon: strip.it.icon || ""; name: strip.it.app || "" }
    IconBox { visible: !app.visible; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 34; path: WeekLook.icons[strip.it.mark] || ""; hue: WeekLook.hueFor(strip.it.mark) }
    TwoLines { id: words; anchors { left: parent.left; leftMargin: 58; right: buttons.left; rightMargin: 12; verticalCenter: parent.verticalCenter } titleSize: 14; textSize: 12; title: strip.it.title; text: strip.it.text }
    Row {
        id: buttons
        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
        spacing: 8
        PushButton { height: 30; text: qsTr("It’s fine"); onClicked: strip.fine() }
        PushButton { height: 30; primary: true; visible: strip.it.kind !== "crash" || !strip.it.key || Weekly.diaryPage(strip.it.key) !== ""; text: strip.it.button; onClicked: strip.look() }
    }
}
