import QtQuick
import Zirah.Ui
import Zirah.Widgets

// Notes: the note written last, in the folder Zirah Notes used last
// (Documents until it has used one), its name and first lines
Widget {
    id: w
    title: qsTr("Notes")
    size: Widget.Large
    reads: ["notes"]
    onClicked: ZirahFeeds.open("zirah/notes")

    readonly property var n: ZirahFeeds.notes

    Item {
        width: w.width - 32
        height: w.height - 28
        LayoutMirroring.enabled: Look.rtl
        LayoutMirroring.childrenInherit: true

        ZirahWidgetHead {
            id: head
            anchors.left: parent.left
            icon: "M6 3h9l3 3v15H6z M9 10h6 M9 14h6 M9 18h4"
            text: w.n.has ? w.n.name : qsTr("Notes")
        }

        Label {
            visible: w.n.has === true
            anchors.top: head.bottom
            anchors.topMargin: 8
            anchors.bottom: when.top
            anchors.bottomMargin: 6
            width: parent.width
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            clip: true
            text: w.n.text || ""
        }
        Label {
            id: when
            visible: w.n.has === true
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            small: true
            muted: true
            text: w.n.when || ""
        }

        // No note yet
        Column {
            visible: w.n.has === false
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            spacing: 4
            Label { width: parent.width; bold: true; wrapMode: Text.Wrap; text: qsTr("No notes yet") }
            Label { width: parent.width; small: true; muted: true; wrapMode: Text.Wrap; text: qsTr("The note you wrote last in Zirah Notes shows here.") }
        }
    }
}
