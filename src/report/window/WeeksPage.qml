import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// A shelf of weeks: one notebook for each, the taller the more went online, a
// ribbon in the ones that had something to look at.
PageBody {
    id: page
    readonly property var all: Weekly.weeks
    property string picked: Report.week
    readonly property var book: all.find(b => b.key === picked) || all[0] || ({})
    readonly property int perShelf: 13
    // Newest first in the list; on the shelf the years run on from the left
    readonly property int shelves: Math.max(1, Math.min(4, Math.ceil(all.length / perShelf)))
    readonly property real biggest: { let m = 1; for (const b of all) m = Math.max(m, b.bytes); return m }
    readonly property var colours: ["#9F3A2B", "#4A6A8F", "#5B7F4B", "#C08A2E", "#6D5A9C", "#2F7F86"]
    note: qsTr("Kept for a year, in your home folder. After 30 days the names of sites go and the counts stay.")
    // A notebook's ribbon, with its swallow's tail
    component Marker: Canvas {
        property color ink: "#F59E0B"
        property color edge: "transparent"
        width: 9; height: 26
        onInkChanged: requestPaint()
        onEdgeChanged: requestPaint()
        onPaint: {
            const g = getContext("2d"); g.reset()
            g.beginPath(); g.moveTo(0, 0); g.lineTo(width, 0); g.lineTo(width, height); g.lineTo(width / 2, height - 4); g.lineTo(0, height); g.closePath()
            g.fillStyle = ink; g.fill()
            if (edge.a > 0) { g.strokeStyle = edge; g.lineWidth = 1; g.stroke() }
        }
    }
    // The oldest shelf first, each full but the first
    function shelf(i) { const end = all.length - (shelves - 1 - i) * perShelf, old = all.slice().reverse(); return old.slice(Math.max(0, end - perShelf), end) }
    RowLayout {
        Layout.fillWidth: true
        Column {
            Layout.fillWidth: true
            spacing: 2
            Text { text: qsTr("Earlier weeks"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
            Text { width: parent.width; wrapMode: Text.Wrap; text: page.all.length === 0 ? (Weekly.when === "never" ? qsTr("The professor doesn’t write at the moment.") : qsTr("The first report comes on %1, after one whole week.", "a date").arg(Weekly.firstDay)) : qsTr("The taller the notebook, the more went online."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
        }
        Row {
            visible: page.all.some(b => b.marked)
            spacing: 7
            Marker { height: 20; ink: WeekLook.mono ? WeekLook.ink : "#F59E0B" }
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Had something to look at", "a week"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        }
    }
    Rectangle {
        id: wall
        Layout.fillWidth: true; Layout.fillHeight: true
        Layout.minimumHeight: 190 * Math.min(2, page.shelves)
        radius: WeekLook.cardR
        color: WeekLook.mono ? WeekLook.paper : WeekLook.dk ? WeekLook.w(0.03) : WeekLook.unix ? "#B4B8C5" : WeekLook.gray ? "#E4E4E4" : "#F6F1EA"
        border.width: 1; border.color: WeekLook.cardBorder
        clip: true
        Flickable {
            id: view
            anchors.fill: parent; anchors.margins: 1
            readonly property real shelfH: Math.max(186, Math.min(236, height / Math.min(2, page.shelves)))
            contentHeight: shelfH * page.shelves
            interactive: contentHeight > height + 1
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            Component.onCompleted: contentY = Math.max(0, contentHeight - height)
            onContentHeightChanged: contentY = Math.max(0, contentHeight - height)
            WheelHandler { acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad; enabled: view.interactive; onWheel: (e) => view.contentY = Math.max(0, Math.min(view.contentHeight - view.height, view.contentY - (e.pixelDelta.y || e.angleDelta.y / 2))) }
            Repeater {
                model: page.shelves
                delegate: Item {
                    id: board
                    required property int index
                    width: view.width; height: view.shelfH; y: index * view.shelfH
                    // The board they stand on
                    Rectangle {
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                        height: 12
                        gradient: Gradient {
                            GradientStop { position: 0; color: WeekLook.mono ? WeekLook.ink : WeekLook.dk ? "#6B4F35" : WeekLook.classic ? "#7A6248" : "#B98A5C" }
                            GradientStop { position: 1; color: WeekLook.mono ? WeekLook.ink : WeekLook.dk ? "#4A3523" : WeekLook.classic ? "#7A6248" : "#8F6539" }
                        }
                    }
                    Row {
                        anchors { left: parent.left; leftMargin: 30; bottom: parent.bottom; bottomMargin: 12 }
                        spacing: Math.max(3, Math.min(8, (view.width - 220 - page.perShelf * 46) / page.perShelf))
                        Repeater {
                            model: page.shelf(board.index)
                            delegate: Item {
                                id: one
                                required property var modelData
                                readonly property bool on: modelData.key === page.book.key
                                readonly property color cover: page.colours[(modelData.month + 5) % 6]     // a colour a month
                                readonly property color back: WeekLook.mono ? (on ? WeekLook.ink : WeekLook.paper) : WeekLook.classic ? WeekLook.hue(cover).mid : WeekLook.dk ? WeekLook.mix(cover, "#18181B", 0.15) : cover
                                readonly property color ink: WeekLook.mono && !on ? WeekLook.ink : WeekLook.mono ? WeekLook.paper : "#FFFFFF"
                                width: 38 + (modelData.number * 7) % 9
                                height: view.shelfH - 12
                                activeFocusOnTab: true
                                Accessible.role: Accessible.RadioButton
                                Accessible.checked: on
                                Accessible.name: modelData.when + ". " + modelData.name
                                Accessible.onPressAction: page.picked = modelData.key
                                Keys.onSpacePressed: page.picked = modelData.key
                                Keys.onReturnPressed: Report.open(modelData.key)
                                Rectangle {       // the ring round the one that's picked
                                    visible: one.on && !WeekLook.mono
                                    anchors.fill: spine; anchors.margins: -4; radius: WeekLook.square ? 0 : 6
                                    color: "transparent"; border.width: 2; border.color: WeekLook.accent
                                }
                                Rectangle { visible: one.activeFocus; anchors.fill: spine; anchors.margins: -7; color: "transparent"; border.width: 2; border.color: Theme.c.accent }
                                Rectangle { visible: one.on && WeekLook.mono; x: spine.x + 3; y: spine.y + 3; width: spine.width; height: spine.height; color: WeekLook.ink }
                                Rectangle {
                                    id: spine
                                    width: parent.width
                                    height: Math.round(Math.max(64, Math.min(1, Math.pow(one.modelData.bytes / page.biggest, 0.6)) * (view.shelfH - 66) + 8))
                                    y: parent.height - height - (one.on ? 14 : 0)
                                    Behavior on y { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durFast } }
                                    topLeftRadius: WeekLook.square ? 0 : 3; topRightRadius: topLeftRadius
                                    color: one.back
                                    border.width: WeekLook.mono ? 1.5 : WeekLook.classic ? 1 : 0; border.color: WeekLook.mono ? WeekLook.ink : "#2A2D38"
                                    Rectangle { x: 5; y: 12; width: parent.width - 10; height: 2; color: one.ink; opacity: WeekLook.mono ? 1 : 0.45 }
                                    Rectangle { x: 5; y: 17; width: parent.width - 10; height: 2; color: one.ink; opacity: WeekLook.mono ? 1 : 0.45 }
                                    Marker { visible: one.modelData.marked; x: parent.width - 17; y: -8; ink: WeekLook.mono ? WeekLook.ink : "#F59E0B"; edge: WeekLook.mono ? WeekLook.paper : "transparent" }
                                    Text { anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 7 } text: one.modelData.label; color: one.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
                                }
                                MouseArea { id: bookMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.picked = one.modelData.key; onDoubleClicked: Report.open(one.modelData.key) }
                                // A spine shows only the week's number: its tip, which week
                                HoverTip { target: one; hovered: bookMouse.containsMouse; text: one.modelData.when + ". " + one.modelData.name }
                            }
                        }
                    }
                }
            }
        }
        Professor { anchors { right: parent.right; rightMargin: 24; bottom: parent.bottom; bottomMargin: 12 } width: Math.min(246, wall.height - 24, wall.width - 700); height: width; move: "books"; visible: wall.width > 840 }
        ScrollBar { flickable: view; anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: 5; bottom: parent.bottom; bottomMargin: 5 } }
    }
    PlainCard {
        visible: page.all.length > 0
        Layout.fillWidth: true
        // (Urdu's and Pashto's letters stand taller)
        Layout.preferredHeight: Math.max(136, factRow.y + factRow.height + 14)
        Column {
            id: head
            x: 18; y: 14; width: parent.width - 36 - acts.width - 14
            spacing: 2
            Text { text: page.book.when || ""; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
            Text { width: parent.width; elide: Text.ElideRight; text: page.book.name || ""; textFormat: Text.PlainText; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(16.5); font.weight: Font.Bold }
        }
        Row {
            id: acts
            anchors { right: parent.right; rightMargin: 16 } y: 16
            spacing: 8
            PushButton { height: 30; text: qsTr("Delete…"); onClicked: Report.askDelete(page.book.key, page.book.title) }
            PushButton { height: 30; primary: true; text: qsTr("Open week %1").arg(page.book.label || ""); onClicked: Report.open(page.book.key) }
        }
        Row {
            x: 18; y: Math.max(76, head.y + head.height + 6); width: parent.width - 36
            readonly property var facts: page.book.key ? Weekly.facts(page.book.key) : []
            id: factRow
            spacing: 12
            Repeater {
                model: factRow.facts
                delegate: Item {
                    id: fact
                    required property var modelData
                    width: (factRow.width - 24) / 3; height: Math.max(44, lines.implicitHeight)
                    IconBox { id: box; anchors.verticalCenter: parent.verticalCenter; size: 32; path: WeekLook.icons[fact.modelData.icon] || ""; hue: WeekLook.hueFor(fact.modelData.icon) }
                    TwoLines { id: lines; anchors { left: box.right; leftMargin: 10; right: parent.right; verticalCenter: parent.verticalCenter } one: true; spacing: 0; titleSize: 13; textSize: 12; title: fact.modelData.title; text: fact.modelData.text }
                }
            }
        }
    }
    buttons: [
        PushButton { height: 30; text: qsTr("How he counts"); onClicked: Report.go("how") },
        PushButton { height: 30; text: qsTr("His Mondays…", "a button to the settings of the professor's weekly report"); onClicked: Weekly.open("page:notifications/weekly") }
    ]
}
