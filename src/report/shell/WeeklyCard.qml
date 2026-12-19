import QtQuick
import Ferrix.Ui
import Ferrix.Shell

// Monday's card: last week in four lines from the professor, top right below the
// bar (SecurityPrompts.qml). Later, or no answer, and it goes; the dot on his
// face stays until the report is read. It never takes the keyboard.
Rectangle {
    id: card
    property string week: ""
    signal gone()
    readonly property var it: week !== "" ? Weekly.card(week) : ({})
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property bool hovered: over.hovered
    // (Control Panel › Notifications hides him; what he has to say still comes)
    readonly property bool him: Shell.prefs["professor.show"] !== false
    width: 460
    height: hero.height + rows.height + foot.height + 2
    radius: t.popRadius
    color: t.popSolid
    border.width: 1
    border.color: t.popBorder
    Accessible.role: Accessible.AlertMessage
    Accessible.name: (it.hello || "") + " " + (it.sub || "") + " " + (it.rows || []).map(r => r.text).join(" ")
    HoverHandler { id: over }

    // Drops in from the bar
    onVisibleChanged: if (visible && !Theme.reduceMotion) dropIn.restart()
    transform: Translate { id: drop }
    ParallelAnimation {
        id: dropIn
        NumberAnimation { target: drop; property: "y"; from: -16; to: 0; duration: Theme.durSlow; easing.type: Easing.OutBack; easing.overshoot: 0.8 }
        NumberAnimation { target: card; property: "opacity"; from: 0; to: 1; duration: Theme.dur }
    }

    Rectangle {
        id: hero
        readonly property var h: WeekLook.hero(WeekLook.coat)
        x: 1; y: 1; width: parent.width - 2
        height: Math.max(card.him ? 130 : 0, words.implicitHeight + 32)
        topLeftRadius: Math.max(0, card.radius - 1); topRightRadius: topLeftRadius
        gradient: Gradient {
            orientation: hero.h.vertical ? Gradient.Vertical : Gradient.Horizontal
            GradientStop { position: 0; color: hero.h.stops[0] }
            GradientStop { position: 0.55; color: hero.h.stops[1] }
            GradientStop { position: 1; color: hero.h.stops[2] }
        }
        Professor { visible: card.him; x: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: -1; width: 126; height: 126; move: "hello" }
        Column {
            id: words
            x: card.him ? 146 : 18; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 18
            spacing: 3
            Text { width: parent.width; wrapMode: Text.Wrap; text: card.it.hello || ""; color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold }
            Text { width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.12; text: card.it.sub || ""; color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(14) }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: card.mono ? card.t.text : hero.h.border }
    }
    Column {
        id: rows
        anchors.top: hero.bottom; anchors.topMargin: 0
        x: 17; width: parent.width - 34
        topPadding: 4; bottomPadding: 4
        Repeater {
            model: card.it.rows || []
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                width: rows.width; height: line.implicitHeight + 20
                Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: card.mono ? card.t.text : card.t.divider }
                PathIcon { y: 10 + (Theme.fs(13.5) * 1.25 - size) / 2; size: 18; lineWidth: 2; path: WeekLook.icons[row.modelData.icon] || ""; color: WeekLook.hue(WeekLook.hueFor(row.modelData.icon)).ink }
                Text {
                    id: line
                    x: 30; y: 10; width: parent.width - x
                    wrapMode: Text.Wrap; textFormat: Text.PlainText; lineHeight: 1.12
                    text: row.modelData.text
                    color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(13.5)
                }
            }
        }
    }
    Rectangle {
        id: foot
        x: 1; width: parent.width - 2
        anchors.top: rows.bottom
        height: buttons.height + 24
        bottomLeftRadius: Math.max(0, card.radius - 1); bottomRightRadius: bottomLeftRadius
        color: card.mono ? card.t.popSolid : Qt.alpha(card.t.text, 0.04)
        Rectangle { width: parent.width; height: 1; color: card.mono ? card.t.text : card.t.divider }
        Text {
            anchors { left: parent.left; leftMargin: 16; right: buttons.left; rightMargin: 10; verticalCenter: buttons.verticalCenter }
            elide: Text.ElideRight
            text: card.it.foot || ""
            color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            id: buttons
            anchors { right: parent.right; rightMargin: 13 } y: 12
            spacing: 8
            PushButton { height: 34; fontSize: 13.5; padding: 14; text: qsTr("Later"); onClicked: card.gone() }
            PushButton { height: 34; fontSize: 13.5; padding: 14; primary: true; text: qsTr("Read it", "the professor's weekly report"); onClicked: { const w = card.week; card.gone(); Weekly.open("app:org.ferrix.WeeklyReport " + w) } }
        }
    }
}
