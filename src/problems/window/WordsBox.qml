import QtQuick
import Zirah.Ui

// A few lines in the person's own words, with a hint while it's empty; their
// spelling is checked (one place for all of them: "Don't check spelling here").
Rectangle {
    id: box
    property alias text: edit.text
    property string placeholder: ""
    property string name: ""
    signal edited(string text)
    readonly property var c: Theme.c
    radius: c.fieldRadius
    color: c.fieldBg
    border.width: edit.activeFocus && !c.square ? 2 : 1
    border.color: edit.activeFocus ? c.accent : c.fieldBorder
    clip: true
    Flickable {
        id: flick
        anchors.fill: parent; anchors.margins: 10
        contentWidth: width; contentHeight: edit.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        function follow(r) {
            if (contentY >= r.y) contentY = r.y
            else if (contentY + height <= r.y + r.height) contentY = r.y + r.height - height
        }
        TextEdit {
            id: edit
            width: flick.width
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            selectByMouse: true
            color: box.c.fieldText
            selectionColor: box.c.accent
            selectedTextColor: "#FFFFFF"
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
            Accessible.role: Accessible.EditableText
            Accessible.name: box.name || box.placeholder
            onTextChanged: box.edited(text)
            onCursorRectangleChanged: flick.follow(cursorRectangle)
            Keys.onTabPressed: (e) => { nextItemInFocusChain().forceActiveFocus(); e.accepted = true }
            SpellCheck { field: "problems/words"; place: qsTr("Your words in Report a problem"); app: "Report a problem" }
        }
    }
    Text {
        x: 10; y: 10; width: parent.width - 20
        visible: edit.text === "" && !edit.preeditText
        text: box.placeholder
        wrapMode: Text.Wrap
        color: box.c.muted; opacity: 0.8
        font: edit.font
    }
    MouseArea { anchors.fill: parent; z: -1; onClicked: edit.forceActiveFocus() }
}
