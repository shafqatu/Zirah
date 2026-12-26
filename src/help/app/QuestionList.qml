import QtQuick
import Zirah.Ui
import Zirah.Help
import "help/Pages.js" as Pages

// The questions of a topic, those about an app or a Control Panel page
// (what F1 and the question marks open when there are several), or "Your
// first day" (Pages.firstDay).
Item {
    id: view
    property var host
    property var what: ({})
    readonly property bool topic: what.view === "topic"
    readonly property bool first: what.view === "first"
    readonly property var pages: first ? Pages.firstDayPages()
                               : topic ? (Pages.topic(what.id) || { pages: [] }).pages : Pages.about(what.view === "about" && what.id.startsWith("app:") ? what.id.slice(4) : what.id || "")
    readonly property string icon: first ? "org.zirah.Help" : topic ? (Pages.topic(what.id) || {}).icon || "" : what.view !== "about" ? "" : what.id.startsWith("app:") ? what.id.slice(4) : "cp:" + what.id.slice(5).split("/")[0]

    // The topics' names, when there are several
    readonly property bool mixed: pages.some(p => p.topic !== pages[0].topic)

    HelpBar { id: bar; width: parent.width; host: view.host; name: "" }
    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom }
        contentWidth: width; contentHeight: list.height + 34
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: list
            x: 22; y: 18
            width: flick.width - 44
            spacing: 2
            Row {
                x: 12
                height: 62
                spacing: 16
                TopicIcon { anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -5; size: 44; icon: view.icon }
                Text {
                    anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -5
                    text: view.what.name || ""
                    color: Theme.c.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(25); font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
            }
            Repeater {
                model: view.pages
                delegate: QuestionRow {
                    required property var modelData
                    width: list.width
                    text: modelData.q
                    side: view.topic || !view.mixed ? "" : (Pages.topic(modelData.topic) || {}).name || ""
                    onClicked: view.host.openPage(modelData.id)
                }
            }
        }
    }
    ScrollBar { anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: parent.bottom; flickable: flick }
}
