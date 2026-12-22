import QtQuick
import Zirah.Ui

// A labelled field in a sheet, 34 px high like the design's; optionally a
// chip after it (Strong), buttons after that, and a problem under it. With
// multiline, a box for notes that grows with its text.
Column {
    id: sf
    property string label: ""
    property string placeholder: ""
    property bool mono: false
    property bool secret: false          // dots instead of the text
    property bool multiline: false
    property string chip: ""
    property string chipKind: "ok"       // ok, warn
    property string problem: ""
    property int minLines: 1
    // Spell check (the notes; never a password)
    property bool spellcheck: false
    readonly property string value: multiline ? area.text : field.text
    property alias field: field
    property alias area: area
    default property alias trailing: trailingRow.data
    signal accepted()
    signal edited()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    width: parent ? parent.width : 0
    spacing: 4

    function setValue(v) {
        if (multiline) area.text = v
        else field.text = v
    }
    function focusField(selectAll) {
        if (multiline) area.forceActiveFocus()
        else {
            field.input.forceActiveFocus()
            if (selectAll) field.input.selectAll()
            else field.input.cursorPosition = field.input.text.length
        }
    }

    Text {
        visible: sf.label !== ""
        text: sf.label
        color: sf.t.muted
        font.family: sf.t.font; font.pixelSize: Theme.fs(12)
    }
    Row {
        width: parent.width
        spacing: 8
        Field {
            id: field
            visible: !sf.multiline
            width: parent.width - (chipBox.visible ? chipBox.width + 8 : 0) - (trailingRow.width > 0 ? trailingRow.width + 8 : 0)
            implicitHeight: 34
            mono: sf.mono
            warn: sf.problem !== ""
            placeholder: sf.placeholder
            name: sf.label
            input.echoMode: sf.secret ? TextInput.Password : TextInput.Normal
            input.font.pixelSize: Theme.fs(13)
            onAccepted: sf.accepted()
            onEdited: sf.edited()
        }
        Rectangle {
            visible: sf.multiline
            width: parent.width
            height: Math.max(34 + (sf.minLines - 1) * 18, Math.min(area.contentHeight + 16, 120))
            radius: sf.c.fieldRadius
            color: sf.c.fieldBg
            border.width: area.activeFocus && !sf.c.square ? 2 : 1
            border.color: area.activeFocus ? sf.c.accent : sf.c.fieldBorder
            Flickable {
                id: areaFlick
                anchors.fill: parent; anchors.margins: 8
                clip: true
                contentWidth: width
                contentHeight: area.contentHeight
                boundsBehavior: Flickable.StopAtBounds
                TextEdit {
                    id: area
                    width: areaFlick.width
                    wrapMode: TextEdit.Wrap
                    color: sf.c.fieldText
                    selectionColor: sf.c.accent; selectedTextColor: "#FFFFFF"
                    selectByMouse: true
                    font.family: sf.t.font; font.pixelSize: Theme.fs(13)
                    Accessible.role: Accessible.EditableText
                    Accessible.name: sf.label
                    Keys.onTabPressed: (e) => { nextItemInFocusChain(true).forceActiveFocus(); e.accepted = true }
                    onTextChanged: sf.edited()
                    SpellCheck { active: sf.spellcheck && !sf.secret; field: "passwords/notes"; place: qsTr("Passwords’ notes"); app: "Passwords" }
                    onCursorRectangleChanged: {
                        if (cursorRectangle.y < areaFlick.contentY) areaFlick.contentY = cursorRectangle.y
                        else if (cursorRectangle.y + cursorRectangle.height > areaFlick.contentY + areaFlick.height)
                            areaFlick.contentY = cursorRectangle.y + cursorRectangle.height - areaFlick.height
                    }
                }
                Text {
                    visible: area.text === "" && !area.preeditText
                    text: sf.placeholder
                    color: sf.c.muted
                    opacity: 0.8
                    font: area.font
                }
            }
        }
        Rectangle {
            id: chipBox
            visible: sf.chip !== "" && !sf.multiline
            anchors.verticalCenter: parent.verticalCenter
            width: chipText.implicitWidth + 16; height: 20
            radius: sf.c.chipRadius
            readonly property bool ok: sf.chipKind === "ok"
            color: sf.c.mono ? Theme.t.cBg : (ok ? Qt.rgba(22 / 255, 163 / 255, 74 / 255, 0.12) : Qt.rgba(217 / 255, 119 / 255, 6 / 255, 0.16))
            border.width: sf.c.mono ? 1 : 0; border.color: Theme.t.cText
            Text {
                id: chipText
                anchors.centerIn: parent
                text: sf.chip
                color: sf.c.mono ? Theme.t.cText : (chipBox.ok ? (sf.t.dark ? "#4ADE80" : "#15803D") : (sf.t.dark ? "#FBBF24" : "#B45309"))
                font.family: sf.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
            }
        }
        Row {
            id: trailingRow
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
        }
    }
    Text {
        visible: sf.problem !== ""
        width: parent.width
        wrapMode: Text.Wrap
        text: sf.problem
        color: sf.t.danger
        font.family: sf.t.font; font.pixelSize: Theme.fs(12)
    }
}
