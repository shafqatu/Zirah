import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "AiPaint.js" as AiPaint
import "DiaryLook.js" as Look

// Putting a locker back, and how it went (the board LockerRewind, "Putting it
// back" and "It's back"). The work runs by itself: closing this sheet, or the
// window, leaves it going.
NetSheet {
    id: sheet
    property var app: ({})
    property var way: null               // the one picked, while its page is open
    property string now: ""              // the version before
    readonly property var g: Diary.going
    readonly property string state1: g.state || ""
    readonly property bool going: state1 === "going"
    readonly property bool undo: g.undo === true
    readonly property string name: g.name || ""
    readonly property var mood: AiPaint.tones(t, { mono: c.mono, text: t.text, muted: t.muted, bg: c.bg })
    readonly property string iso: g.day || (way ? way.day : "")
    readonly property string day: iso === "" ? "" : dayWord(iso)
    cardWidth: 560
    Accessible.name: title.text
    function dayWord(x) { const n = Look.daysAgo(x); return n === 0 ? qsTr("today") : n === 1 ? qsTr("yesterday") : n < 7 ? Say.date(Look.dateOf(x), "dddd") : Say.date(Look.dateOf(x), "d MMMM") }
    function clockOf(secs) { const x = new Date(secs * 1000); return Look.clock(x.getHours() * 3600 + x.getMinutes() * 60) }
    onState1Changed: if (state1 !== "") open = true
    onClosing: Diary.goingSeen()
    Component.onCompleted: if (state1 !== "") open = true

    component Words: Text {
        textFormat: Text.PlainText
        color: sheet.t.text
        font.family: sheet.t.font; font.pixelSize: Theme.fs(13)
        wrapMode: Text.Wrap
    }

    // ---- what it is
    Words {
        id: title
        width: parent.width
        font.pixelSize: Theme.fs(17); font.weight: Font.Bold
        text: sheet.state1 === "failed" ? qsTr("%1 wasn’t put back").arg(sheet.name)
            : sheet.state1 === "done" ? (sheet.undo ? qsTr("%1 is as it was before").arg(sheet.name) : qsTr("%1 is back to %2").arg(sheet.name).arg(sheet.day))
            : sheet.undo ? qsTr("Putting %1 back as it was before").arg(sheet.name) : qsTr("Putting %1 back to %2").arg(sheet.name).arg(sheet.day)
        Accessible.role: Accessible.Heading; Accessible.name: text
    }

    // ---- on the way
    Column {
        visible: sheet.going
        width: parent.width
        spacing: 16
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 22
            Column {
                spacing: 7
                DiaryDoor { anchors.horizontalCenter: parent.horizontalCenter; width: 92; height: 124; small: true; mode: "closed"; plate: sheet.now }
                Words { width: 150; horizontalAlignment: Text.AlignHCenter; text: qsTr("Today, kept 7 days"); color: sheet.t.muted; font.pixelSize: Theme.fs(12) }
            }
            PathIcon { y: 50; size: 26; lineWidth: 2; path: sheet.LayoutMirroring.enabled ? "M19 12H5 M11 6l-6 6 6 6" : "M5 12h14 M13 6l6 6-6 6"; color: sheet.t.muted }
            Column {
                spacing: 7
                DiaryDoor { anchors.horizontalCenter: parent.horizontalCenter; width: 92; height: 124; small: true; icon: 38; mode: "open"; app: sheet.app; plate: sheet.way ? sheet.way.version || "" : "" }
                Words { width: 150; horizontalAlignment: Text.AlignHCenter; color: sheet.t.muted; font.pixelSize: Theme.fs(12)
                        text: { const n = sheet.iso === "" ? -1 : Look.daysAgo(sheet.iso); return n === 1 ? qsTr("Yesterday") : n === 0 ? (sheet.way ? qsTr("Today, %1").arg(Say.digits(sheet.clockOf(sheet.way.at))) : qsTr("Today")) : sheet.day } }
            }
        }
        readonly property var order: ["closing", "aside", "opening", "program", "checking"]
        readonly property int at: Math.max(0, order.indexOf(sheet.g.step || "closing"))
        id: work
        Rectangle {
            width: parent.width; height: 8
            radius: sheet.c.square ? 0 : 4
            color: sheet.c.mono ? sheet.c.bg : sheet.mood.none.soft
            border.width: sheet.c.mono ? 1 : 0; border.color: sheet.t.text
            Rectangle {
                height: parent.height; radius: parent.radius
                width: parent.width * Math.min(0.97, (work.at + Math.max(0.1, Math.min(1, Number(sheet.g.part) || 0))) / 5)
                color: sheet.c.mono ? sheet.t.text : sheet.t.accent
                Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durSlow; easing.type: Easing.OutCubic } }
            }
        }
        Column {
            width: parent.width
            spacing: 8
            Repeater {
                model: [{ s: 0, text: work.at > 0 ? qsTr("Closed %1").arg(sheet.name) : qsTr("Closing %1").arg(sheet.name) },
                        { s: 1, text: qsTr("Put today’s locker aside, kept 7 days") },
                        { s: 2, text: sheet.undo ? qsTr("Opening the locker from before") : qsTr("Opening the locker from %1").arg(sheet.day) },
                        { s: 4, text: qsTr("Checking that it starts") }]
                delegate: Row {
                    id: step
                    required property var modelData
                    readonly property bool done: work.at > modelData.s && !(modelData.s === 2 && work.at === 3)
                    readonly property bool now: work.at === modelData.s || (modelData.s === 2 && work.at === 3)
                    width: parent.width
                    spacing: 10
                    Item {
                        width: 18; height: 18
                        PathIcon { visible: step.done; anchors.centerIn: parent; size: 16; lineWidth: 2.4; path: Look.icons.check; color: sheet.mood.ok.ink }
                        Rectangle { visible: !step.done; anchors.centerIn: parent; width: step.now ? 12 : 8; height: width; radius: sheet.c.square ? 0 : width / 2; color: step.now ? (sheet.c.mono ? sheet.t.text : sheet.t.accent) : "transparent"; border.width: 1.5; border.color: step.now ? color : sheet.t.muted
                                    SequentialAnimation on opacity { running: step.now && sheet.going && !Theme.reduceMotion; loops: Animation.Infinite; NumberAnimation { to: 0.35; duration: Theme.durBreath } NumberAnimation { to: 1; duration: Theme.durBreath } } }
                    }
                    Words { width: parent.width - 28; text: step.modelData.text; color: step.done || step.now ? sheet.t.text : sheet.t.muted; font.weight: step.now ? Font.Bold : Font.Normal }
                }
            }
        }
        Words { width: parent.width; color: sheet.t.muted; font.pixelSize: Theme.fs(12.5); text: qsTr("If it doesn’t start, today’s locker comes back by itself.") }
    }

    // ---- it's back
    Column {
        visible: sheet.state1 === "done"
        width: parent.width
        spacing: 14
        Row {
            width: parent.width
            spacing: 14
            Rectangle {
                id: okMark
                width: 40; height: 40; radius: sheet.c.square ? 0 : 20
                color: sheet.mood.ok.soft; border.width: sheet.c.mono ? 1.5 : 0; border.color: sheet.t.text
                PathIcon { anchors.centerIn: parent; size: 22; lineWidth: 2.4; path: Look.icons.check; color: sheet.mood.ok.ink }
            }
            Words {
                width: parent.width - okMark.width - 14
                anchors.verticalCenter: parent.verticalCenter
                text: Say.digits(sheet.undo ? qsTr("The locker you had before is back. It started fine.")
                               : sheet.g.version && sheet.g.at ? qsTr("Version %1, with its settings from %2. It started fine.").arg(sheet.g.version).arg(sheet.clockOf(sheet.g.at))
                               : sheet.g.at ? qsTr("With its settings from %1. It started fine.").arg(sheet.clockOf(sheet.g.at)) : qsTr("It started fine."))
            }
        }
        // The version it left
        Item {
            visible: !sheet.undo && Diary.ways.canSkip === true && sheet.now !== "" && !!sheet.g.version && sheet.g.version !== sheet.now
            width: parent.width; height: Math.max(48, skipTexts.implicitHeight + 8)
            Column {
                id: skipTexts
                anchors.left: parent.left; anchors.right: skipSwitch.left; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Words { width: parent.width; font.weight: Font.DemiBold; text: qsTr("Skip update %1").arg(sheet.now) }
                Words { width: parent.width; color: sheet.t.muted; font.pixelSize: Theme.fs(12); text: qsTr("It updates again when something newer comes") }
            }
            FSwitch { id: skipSwitch; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; checked: sheet.g.skipped === true; onToggled: (on) => Diary.skip(sheet.g.key, on); Accessible.name: qsTr("Skip update %1").arg(sheet.now) }
        }
        // Its changes to their own documents, which stayed
        Column {
            id: docs
            readonly property var list: sheet.undo ? [] : Diary.since.documents || []
            visible: list.length > 0
            width: parent.width
            spacing: 8
            Words { width: parent.width; font.weight: Font.DemiBold; text: docs.list.length === 1 ? qsTr("It changed one of your documents since") : qsTr("It changed %n of your documents since", "", docs.list.length) }
            Repeater {
                model: docs.list.slice(0, 5)
                delegate: Item {
                    id: doc
                    required property var modelData
                    readonly property var w: Diary.fileWords(modelData.path)
                    readonly property string day: Look.isoOf(new Date(modelData.last * 1000))
                    width: parent.width; height: Math.max(44, docTexts.implicitHeight + 6)
                    Rectangle {
                        id: docIcon
                        readonly property var k: Look.kind("file", sheet.t, sheet.c)
                        width: 30; height: 30; anchors.verticalCenter: parent.verticalCenter; radius: sheet.c.square ? 0 : 7
                        color: k.soft; border.width: sheet.c.mono ? 1 : 0; border.color: sheet.t.text
                        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; path: Look.icons.doc; color: parent.k.ink }
                    }
                    Column {
                        id: docTexts
                        anchors.left: docIcon.right; anchors.leftMargin: 12; anchors.right: docButton.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                        Words { width: parent.width; elide: Text.ElideMiddle; wrapMode: Text.NoWrap; text: doc.w.name; font.weight: Font.DemiBold }
                        Words { width: parent.width; color: sheet.t.muted; font.pixelSize: Theme.fs(12); text: Say.digits(qsTr("Changed by it %1 at %2. Left as it is.").arg(sheet.dayWord(doc.day)).arg(sheet.clockOf(doc.modelData.last))) }
                    }
                    DialogButton { id: docButton; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("See the one before"); onClicked: Diary.openOlder(doc.modelData.path) }
                }
            }
            Words { visible: docs.list.length > 5; color: sheet.t.muted; font.pixelSize: Theme.fs(12); text: qsTr("And %n more, in its diary", "", docs.list.length - 5) }
        }
        Words { visible: !sheet.undo; width: parent.width; color: sheet.t.muted; font.pixelSize: Theme.fs(12.5); text: qsTr("Today’s locker is kept until %1.").arg(Say.date(new Date(Date.now() + 7 * 86400000), "d MMMM")) }
    }

    // ---- or not
    Words {
        visible: sheet.state1 === "failed"
        width: parent.width
        text: sheet.g.error || ""
    }

    Row {
        anchors.right: parent.right
        spacing: 8
        DialogButton { visible: sheet.state1 === "done" && !sheet.undo; text: qsTr("Undo"); onClicked: { const k = sheet.g.key, n = sheet.name; Diary.goingSeen(); Diary.undo(k, n) } }
        DialogButton { primary: !sheet.going; text: sheet.going ? qsTr("Hide") : qsTr("Done"); onClicked: sheet.close() }
    }
}
