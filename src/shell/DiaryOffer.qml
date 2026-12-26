import QtQuick
import Zirah.Ui
import Zirah.Shell

// An app in a locker that closed by itself three times since an update is
// offered the day before it, once (Diary, diary.h; the canvas board
// LockerRewind, "Offered by itself"). The days in between: a tick where it ran
// fine, a cross for each time it closed. "Put it back" opens its page with
// that day picked, where what goes back and what stays is said before
// anything happens. Like the cards beside it, it never takes the keyboard.
Rectangle {
    id: card
    property var offer: ({})
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property date day: new Date((offer.day || "2026-01-01") + "T12:00:00")
    // "Monday's update", or the date when it's longer ago than a week
    readonly property bool recent: (Date.now() - day.getTime()) / 86400000 < 7
    readonly property string dayName: recent ? Say.date(day, "dddd") : Say.date(day, "d MMMM")

    height: col.implicitHeight + 36
    radius: t.popRadius
    color: t.popSolid
    border.width: 1
    border.color: t.popBorder
    Accessible.role: Accessible.AlertMessage
    Accessible.name: title.text + ". " + sub.text

    Column {
        id: col
        x: 20; y: 18
        width: parent.width - 40
        spacing: 14
        Row {
            width: parent.width
            spacing: 13
            AppTile { size: 44; appId: card.offer.appId || ""; icon: card.offer.icon || "application-x-executable" }
            Column {
                width: parent.width - 57
                spacing: 3
                Text {
                    id: title
                    width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1
                    textFormat: Text.PlainText
                    text: card.offer.today ? qsTr("%1 has closed by itself %n times since today’s update", "", card.offer.n || 0).arg(card.offer.name || "")
                                           : qsTr("%1 has closed by itself %n times since the update of %2", "", card.offer.n || 0).arg(card.offer.name || "").arg(card.dayName)
                    color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                }
                Text {
                    id: sub
                    width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.2
                    text: qsTr("Put it back to just before the update? What it keeps now is set aside for 7 days.")
                    color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
        Rectangle {
            width: parent.width
            height: week.implicitHeight + 20
            radius: card.square ? 0 : 8
            color: card.mono ? card.t.popSolid : Qt.alpha(card.t.text, 0.05)
            border.width: 1
            border.color: card.mono ? card.t.text : Qt.alpha(card.t.text, 0.09)
            Row {
                id: week
                x: 12; y: 11
                width: parent.width - 24
                Repeater {
                    model: card.offer.days || []
                    delegate: Item {
                        id: oneDay
                        required property var modelData
                        readonly property int bad: modelData.crashes
                        readonly property string says: name.text + ": " + (bad > 0 ? qsTr("closed by itself %n times", "", bad) : modelData.used ? qsTr("ran fine") : qsTr("not used"))
                        width: week.width / Math.max(1, (card.offer.days || []).length)
                        height: 68
                        Accessible.role: Accessible.StaticText
                        Accessible.name: says
                        // The day's mark in words
                        HoverHandler { id: dayHover }
                        HoverTip { target: oneDay; hovered: dayHover.hovered; text: oneDay.says }
                        Column {
                            anchors.bottom: name.top; anchors.bottomMargin: 4
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 3
                            Repeater {
                                // (more than two: the cross once, with the number in it)
                                model: oneDay.bad > 2 || oneDay.bad === 0 ? 1 : oneDay.bad
                                delegate: Rectangle {
                                    width: 22; height: 22
                                    radius: card.square ? 0 : 11
                                    readonly property bool plain: oneDay.bad === 0
                                    color: oneDay.bad > 0 ? (card.mono ? card.t.text : "#F59E0B") : card.mono || !oneDay.modelData.used ? "transparent" : "#16A34A"
                                    border.width: card.mono || !oneDay.modelData.used && plain ? 1 : 0
                                    border.color: card.mono ? card.t.text : Qt.alpha(card.t.text, 0.25)
                                    readonly property color ink: oneDay.bad > 0 ? (card.mono ? card.t.popSolid : "#1F2937") : card.mono ? card.t.text : "#FFFFFF"
                                    PathIcon {
                                        anchors.centerIn: parent
                                        visible: oneDay.bad > 0 && oneDay.bad < 3 || parent.plain && oneDay.modelData.used
                                        size: 14; lineWidth: 2.8; color: parent.ink
                                        path: oneDay.bad > 0 ? "M8 8l8 8 M16 8l-8 8" : "M7 12.5l3.5 3.5L17 9"
                                    }
                                    Text {
                                        anchors.centerIn: parent
                                        visible: oneDay.bad > 2
                                        text: qsTr("%1×").arg(Say.number(oneDay.bad))
                                        color: parent.ink; font.family: card.t.font; font.pixelSize: 12; font.weight: Font.Bold
                                    }
                                }
                            }
                        }
                        Text {
                            id: name
                            anchors.bottom: parent.bottom
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: Say.date(new Date(oneDay.modelData.day + "T12:00:00"), "ddd")
                            color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
            }
        }
        Item {
            width: parent.width
            height: Math.max(buttons.height, versions.implicitHeight)
            Text {
                id: versions
                visible: (card.offer.from || "") !== "" && (card.offer.to || "") !== ""
                anchors.left: parent.left
                anchors.right: buttons.left; anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: qsTr("%1 back to %2").arg(card.offer.from || "").arg(card.offer.to || "")
                color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                id: buttons
                anchors.right: parent.right
                spacing: 10
                PushButton { text: qsTr("Not now"); onClicked: Diary.answerOffer(false) }
                PushButton { primary: true; text: qsTr("Put it back"); onClicked: Diary.answerOffer(true) }
            }
        }
    }
}
