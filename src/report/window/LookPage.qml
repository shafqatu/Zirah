import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// Worth a look: one app, the places it goes to now and what can be done.
PageBody {
    id: page
    readonly property var it: Report.lookAt
    readonly property bool blocked: it.target !== "" && Weekly.blocked.includes(it.key + "|" + it.target)
    spacing: 12
    note: Report.said !== "" ? Report.said : qsTr("Blocking one place doesn’t stop the app. You can lift it any time.")
    RowLayout {
        Layout.fillWidth: true
        spacing: 14
        AppPic { size: 48; key: page.it.key || ""; icon: page.it.icon || ""; name: page.it.app || "" }
        Column {
            Layout.fillWidth: true
            spacing: 2
            Row {
                spacing: 3
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.6; path: WeekLook.icons.back; color: WeekLook.accent }
                LinkText { text: page.it.back || ""; tip: qsTr("Back") + " (Esc)"; font.pixelSize: Theme.fs(12.5); onClicked: Report.go("report") }
            }
            Text { width: parent.width; elide: Text.ElideRight; text: page.it.title || ""; textFormat: Text.PlainText; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
            Text { width: parent.width; elide: Text.ElideRight; text: page.it.sub || ""; textFormat: Text.PlainText; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
        }
        LinkText { text: qsTr("It’s fine, don’t bring it up again"); onClicked: Report.fine(page.it.id, page.it.app, true) }
    }
    RowLayout {
        Layout.fillWidth: true; Layout.fillHeight: true
        Layout.minimumHeight: 290; Layout.maximumHeight: 420
        spacing: 12
        PlacesChart { Layout.fillWidth: true; Layout.fillHeight: true; days: page.it.chart || []; updated: page.it.updated !== undefined ? page.it.updated : -99 }
        HeroCard {
            Layout.preferredWidth: 300; Layout.fillHeight: true
            Text {
                id: says
                x: 18; y: 16; width: parent.width - 36
                text: page.it.says || ""; textFormat: Text.PlainText; wrapMode: Text.Wrap; lineHeight: 1.2
                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.Medium
            }
            Professor { readonly property real room: parent.height - says.y - says.height - 8; width: Math.max(90, Math.min(190, room)); height: width; anchors { right: parent.right; rightMargin: 20; bottom: parent.bottom; bottomMargin: -1 } move: "thinking" }
        }
    }
    PlainCard {
        Layout.fillWidth: true
        Layout.preferredHeight: list.implicitHeight
        Column {
            id: list
            width: parent.width
            Repeater {
                model: page.it.rows || []
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool off: modelData.host !== "" && Weekly.blocked.includes(page.it.key + "|" + modelData.host)
                    width: list.width; height: Math.max(52, words.implicitHeight + 18)
                    Rectangle { visible: row.index > 0; x: 1; width: parent.width - 2; height: 1; color: WeekLook.line }
                    IconBox { id: box; x: 14; anchors.verticalCenter: parent.verticalCenter; size: 32; path: row.modelData.odd ? WeekLook.icons.question : row.modelData.through ? WeekLook.icons.check : WeekLook.icons.shield; hue: row.modelData.odd ? WeekLook.amber : row.modelData.through ? WeekLook.coat : WeekLook.green }
                    TwoLines { id: words; anchors { left: box.right; leftMargin: 12; right: much.left; rightMargin: 12; verticalCenter: parent.verticalCenter } spacing: 0; one: true; middle: true; titleSize: 13.5; textSize: 12; title: row.modelData.name; text: row.modelData.text }
                    Text { id: much; anchors { right: tag.left; rightMargin: 14; verticalCenter: parent.verticalCenter } text: row.modelData.much; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
                    Rectangle {
                        id: tag
                        anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                        readonly property bool stopped: row.off || !row.modelData.through
                        width: Math.max(88, tagText.implicitWidth + 22); height: 24; radius: WeekLook.square ? 0 : 12
                        color: stopped ? WeekLook.okSoft : row.modelData.odd ? WeekLook.oddSoft : WeekLook.noneSoft
                        border.width: WeekLook.mono ? 1 : 0; border.color: WeekLook.ink
                        Text { id: tagText; anchors.centerIn: parent; text: row.off ? qsTr("Blocked by you", "a site") : tag.stopped ? qsTr("Stopped", "a site") : qsTr("Let through", "a site"); color: tag.stopped ? WeekLook.okInk : row.modelData.odd ? WeekLook.warnInk : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    }
                }
            }
        }
    }
    Item { Layout.fillHeight: true; Layout.fillWidth: true; Layout.maximumHeight: 8 }
    buttons: [
        PushButton { height: 30; visible: Weekly.diaryPage(page.it.key || "") !== ""; text: qsTr("See its diary"); onClicked: Weekly.open(Weekly.diaryPage(page.it.key)) },
        PushButton { height: 30; visible: Report.wayBack !== ""; text: qsTr("Put it back to %1…", "an app; how it was on a day").arg(Report.wayBackDay); onClicked: Weekly.open(Weekly.diaryPage(page.it.key) + "/back/" + Report.wayBack) },
        PushButton { height: 30; visible: (page.it.target || "") !== ""; enabled: !Report.busy; primary: !page.blocked; text: page.blocked ? qsTr("Let it through again", "a site that's blocked") : qsTr("Block that one place"); onClicked: Report.block(page.it.key, page.it.target, !page.blocked) },
        PushButton { height: 30; visible: (page.it.target || "") === ""; primary: true; text: qsTr("Open Network Monitor…"); onClicked: Weekly.open("app:org.zirah.NetworkMonitor") }
    ]
}
