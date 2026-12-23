import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// Most weeks: nothing new, nothing odd, nothing to do.
PageBody {
    id: page
    readonly property var r: Report.report
    edge: 20
    spacing: 14
    HeadCard {
        Layout.fillWidth: true; Layout.preferredHeight: 206
        move: "sleepy"; picture: 190; gap: 30; titleSize: 28; one: false
        above: page.r.when || ""
        title: page.r.headline || ""
        text: page.r.quietSub || ""
    }
    // Lent this week (src/lend): a quiet week all the same
    LentCard {
        visible: rows.length > 0
        Layout.fillWidth: true; Layout.preferredHeight: implicitHeight
        rows: page.r.lent || []
    }
    GridLayout {
        Layout.fillWidth: true; Layout.fillHeight: true
        columns: 3; columnSpacing: 12; rowSpacing: 12
        uniformCellWidths: true
        Repeater {
            model: page.r.tiles || []
            delegate: PlainCard {
                id: tile
                required property var modelData
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.minimumHeight: Math.max(74, words.implicitHeight + 22)
                IconBox { id: box; x: 14; anchors.verticalCenter: parent.verticalCenter; size: 34; path: WeekLook.icons[tile.modelData.icon] || ""; hue: WeekLook.hueFor(tile.modelData.icon) }
                TwoLines { id: words; anchors { left: box.right; leftMargin: 11; right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } titleSize: 13.5; textSize: 12; title: tile.modelData.title; text: tile.modelData.text }
            }
        }
    }
    link: qsTr("Earlier weeks")
    onLinkClicked: Report.go("weeks")
    link2: qsTr("The whole report")
    onLink2Clicked: Report.go("whole")
    buttons: [
        PushButton { height: 30; visible: Weekly.when === "every"; text: qsTr("Only write when something’s new"); onClicked: { Weekly.when = "new"; Report.say(qsTr("He writes only when something is new. Control Panel › Notifications changes it back.")) } },
        PushButton { height: 30; primary: true; text: qsTr("OK"); onClicked: Report.close() }
    ]
}
