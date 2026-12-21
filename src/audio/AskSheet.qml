import QtQuick
import Zirah.Ui
import Zirah.Audio

// A small question over the window: a name to type (a new playlist, a new
// name for one) or a yes to give (deleting one).
Item {
    id: ask
    anchors.fill: parent
    visible: false
    z: 60
    property string title: ""
    property string text: ""
    property string okText: qsTr("OK")
    property bool withName: true
    property bool danger: false
    property var onAnswer: null
    property alias name: field.text

    function open(titleText, bodyText, ok, initialName, withField, isDanger, then) {
        title = titleText
        text = bodyText
        okText = ok
        withName = withField
        danger = isDanger
        field.text = initialName || ""
        onAnswer = then
        visible = true
        if (withField) field.input.forceActiveFocus()
    }
    function answer() {
        const then = onAnswer
        visible = false
        if (then) then(field.text.trim())
    }

    Rectangle { anchors.fill: parent; color: Theme.t.ovBg; MouseArea { anchors.fill: parent; onClicked: ask.visible = false } }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: 380; height: col.height + 36
        Column {
            id: col
            x: 20; y: 18; width: parent.width - 40
            spacing: 12
            Text { text: ask.title; color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold }
            Text { visible: ask.text !== ""; width: parent.width; wrapMode: Text.WordWrap; text: ask.text; color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
            Field { id: field; visible: ask.withName; width: parent.width; onAccepted: ask.answer() }
            Row {
                anchors.right: parent.right
                spacing: 8
                PageButton { text: qsTr("Cancel"); onClicked: ask.visible = false }
                PageButton { primary: true; text: ask.okText; enabled: !ask.withName || field.text.trim() !== ""; onClicked: ask.answer() }
            }
        }
    }
    Keys.onEscapePressed: visible = false
}
