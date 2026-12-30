import QtQuick
import Zirah.Ui
import Zirah.Help
import "help/Pages.js" as Pages

// Help's first page: "What would you like to do?", a box for the person's own
// words, a few things people ask most, and the eight topics. Typing puts the
// pages that answer in the topics' place, as they type.
Flickable {
    id: view
    property var host
    property alias query: input.text
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool typed: query.trim() !== ""
    readonly property var hits: typed ? Pages.find(query, 7) : []
    property int current: 0
    onHitsChanged: current = 0
    function focusField() { input.forceActiveFocus() }
    contentWidth: width
    contentHeight: body.y + body.height + 24
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    component Choice: Rectangle {
        id: choice
        property string text: ""
        signal clicked()
        width: Math.min(words.implicitWidth + 28, parent ? parent.width : 400); height: Math.max(34, Theme.fs(13.5) * 2.5)
        radius: view.c.square ? 0 : height / 2
        color: press.pressed ? view.t.press : press.containsMouse ? view.c.hover : view.c.card
        border.width: activeFocus ? 2 : 1
        border.color: activeFocus ? view.c.accent : view.c.cardBorder
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: clicked()
        Keys.onReturnPressed: clicked()
        Keys.onSpacePressed: clicked()
        Text { id: words; anchors.centerIn: parent; width: Math.min(implicitWidth, parent.width - 28); elide: Text.ElideRight; text: choice.text; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Medium }
        MouseArea { id: press; anchors.fill: parent; hoverEnabled: true; onClicked: choice.clicked() }
    }

    Item {
        id: head
        x: 26; width: view.width - 52
        height: Math.max(him.visible ? him.height + 8 : 0, asking.height + (him.visible ? 16 : 52))
        Professor {
            id: him
            visible: view.host.him && head.width > 420
            active: visible && view.visible
            width: Math.min(208, Math.round(head.width * 0.24)); height: width
            anchors.bottom: parent.bottom
            move: view.typed && !view.hits.length ? "thinking" : "reads"
            onMoveChanged: play()
            description: view.typed && !view.hits.length ? qsTr("The professor is thinking") : qsTr("The professor is reading a big book")
        }
        Column {
            id: asking
            x: him.visible ? him.width + 22 : 0
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x
            spacing: 12
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("What would you like to do?")
                color: view.c.text
                font.family: view.t.font; font.pixelSize: Theme.fs(25); font.weight: Font.Bold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Rectangle {
                width: Math.min(620, parent.width); height: Math.max(46, Theme.fs(16.5) * 2.7)
                radius: view.c.square ? 0 : 9
                color: view.c.fieldBg
                border.width: input.activeFocus ? 2 : 1
                border.color: input.activeFocus ? view.c.accent : view.c.fieldBorder
                PathIcon { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; color: view.c.muted; path: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 0 0 0-13 M15.5 15.5L20 20" }
                TextInput {
                    id: input
                    anchors.fill: parent; anchors.leftMargin: 42; anchors.rightMargin: 38
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    color: view.c.fieldText
                    selectionColor: view.c.accent; selectedTextColor: view.t.onAccent
                    selectByMouse: true
                    maximumLength: 200
                    font.family: view.t.font; font.pixelSize: Theme.fs(16.5)
                    Accessible.role: Accessible.EditableText
                    Accessible.name: qsTr("Search Help")
                    activeFocusOnTab: true
                    Keys.onDownPressed: view.current = Math.min(view.hits.length - 1, view.current + 1)
                    Keys.onUpPressed: view.current = Math.max(0, view.current - 1)
                    Keys.onReturnPressed: if (view.hits.length) view.host.openPage(view.hits[view.current].id); else if (view.typed) view.host.ask(view.query)
                }
                Text {
                    anchors.fill: input; verticalAlignment: Text.AlignVCenter
                    visible: input.text === "" && !input.preeditText
                    text: qsTr("Try “text too small” or “printer”")
                    elide: Text.ElideRight
                    color: view.c.muted
                    font: input.font
                }
                Rectangle {
                    id: clearButton
                    visible: input.text !== ""
                    anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                    width: 28; height: 28; radius: view.c.square ? 0 : 14
                    color: clearMouse.containsMouse ? view.c.hover : "transparent"
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Clear")
                    PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.2; color: view.c.muted; path: "M5 5l14 14 M19 5L5 19" }
                    MouseArea { id: clearMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { input.text = ""; input.forceActiveFocus() } }
                    HoverTip { target: clearButton; hovered: clearMouse.containsMouse; text: qsTr("Clear") }
                }
            }
            Flow {
                width: parent.width
                spacing: 7
                Repeater {
                    model: Pages.starters.map(Pages.byId).filter(Boolean)
                    delegate: Choice { required property var modelData; text: modelData.q; onClicked: view.host.openPage(modelData.id) }
                }
                Choice { text: Pages.firstDay.name; property string command: "first"; onClicked: view.host.run("first") }
                Choice { text: qsTr("Take the tour"); property string command: "tour"; onClicked: view.host.run("tour") }
            }
        }
    }

    Item {
        id: body
        x: 26; width: view.width - 52
        y: head.height        // he sits on its line
        height: 17 + (view.typed ? found.height : topics.height)
        Rectangle { width: parent.width; height: 1; color: view.c.divider }

        Grid {
            id: topics
            visible: !view.typed
            y: 17
            width: parent.width
            columns: width > 820 ? 4 : width > 480 ? 2 : 1
            spacing: 10
            // As tall as the window leaves room for, two rows of four
            readonly property real cell: Math.max(Theme.fs(14.5) * 6.4, Math.min(176, (view.height - body.y - 17 - 24 - 10) / 2))
            // …and never less than the tallest one's words need (a name on two
            // lines and three of its line, in a narrow window or a long language)
            readonly property real need: {
                let most = 0
                for (let i = 0; i < children.length; ++i) if (children[i].need !== undefined) most = Math.max(most, children[i].need)
                return most
            }
            Repeater {
                model: Pages.topics
                delegate: Rectangle {
                    id: topic
                    required property var modelData
                    width: (topics.width - (topics.columns - 1) * topics.spacing) / topics.columns
                    height: Math.max(topics.columns === 4 ? topics.cell : Theme.fs(14.5) * 5.4, topics.need)
                    readonly property real need: Math.max(pic.height, words.implicitHeight) + 24
                    radius: view.c.radius
                    color: press.pressed ? view.t.press : view.c.card
                    border.width: activeFocus || press.containsMouse ? 2 : 1
                    border.color: activeFocus || press.containsMouse ? view.c.accent : view.c.cardBorder
                    activeFocusOnTab: true
                    function go() { view.host.go({ view: "topic", id: modelData.id, name: modelData.name }) }
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.name + ". " + modelData.line
                    Accessible.onPressAction: go()
                    Keys.onReturnPressed: go()
                    Keys.onSpacePressed: go()
                    TopicIcon { id: pic; x: 15; anchors.verticalCenter: parent.verticalCenter; size: 46; icon: topic.modelData.icon }
                    Column {
                        id: words
                        x: pic.x + pic.width + 13; width: parent.width - x - 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Text { width: parent.width; wrapMode: Text.Wrap; text: topic.modelData.name; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; text: topic.modelData.line; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(13.5) }
                    }
                    MouseArea { id: press; anchors.fill: parent; hoverEnabled: true; onClicked: topic.go() }
                }
            }
        }

        Column {
            id: found
            visible: view.typed
            y: 14
            width: parent.width
            spacing: 2
            Repeater {
                model: view.hits
                delegate: QuestionRow {
                    required property var modelData
                    required property int index
                    readonly property var topic: Pages.topic(modelData.topic)
                    width: found.width
                    text: modelData.q; icon: topic.icon; side: topic.name
                    current: index === view.current && input.activeFocus
                    onClicked: view.host.openPage(modelData.id)
                }
            }
            Text {
                visible: !view.hits.length
                width: parent.width; topPadding: 4; leftPadding: 12; bottomPadding: 10; wrapMode: Text.Wrap
                text: qsTr("There’s no page about “%1”.").arg(view.query.trim()) + (view.host.him ? " " + qsTr("Shall I think about it myself?") : "")
                color: view.c.muted
                font.family: view.t.font; font.pixelSize: Theme.fs(15)
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            PushButton {
                visible: !view.hits.length
                x: 12; height: 38; fontSize: 14; padding: 16
                primary: true
                text: qsTr("Ask Professor")
                property string command: "ask"
                onClicked: view.host.run("ask")
            }
        }
    }
    ScrollBar { parent: view; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; flickable: view }
}
