import QtQuick
import Zirah.Ui
import Zirah.Phone
import "Glyphs.js" as G

// New message (canvas board PhoneMessages, step "New message"): pick the
// phone, then the person (the phone's own names, matched as you type, or a
// number), then the words. From an iPhone, one person per message.
Sheet {
    id: sheet
    title: qsTr("New message")
    sheetWidth: 560
    readonly property var win: Window.window
    property string from: Phone.current
    readonly property var fromPhone: Phone.phones.find(p => p.id === from) || ({})
    readonly property bool iphone: fromPhone.kind === "iphone"
    property var to: []          // [{name, number}]
    property var found: []
    onVisibleChanged: if (visible) { from = Phone.current; to = []; field.text = ""; words.text = ""; found = []; field.input.forceActiveFocus() }
    Connections { target: Phone; function onNamesFound(names) { sheet.found = names } }
    function add(p) {
        if (iphone) to = [p]
        else if (!to.some(x => x.number === p.number)) to = to.concat([p])
        field.text = ""
        found = []
    }

    Row {
        spacing: 10
        Text { width: 50; anchors.verticalCenter: parent.verticalCenter; text: qsTr("From"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        Repeater {
            model: Phone.phones
            Rectangle {
                required property var modelData
                readonly property bool on: modelData.id === sheet.from
                width: pl.implicitWidth + 40; height: 30; radius: Theme.c.square ? 0 : 15
                color: on ? win.soft("accent", 0.15) : "transparent"; border.width: 1; border.color: on ? Theme.c.accent : Theme.c.fieldBorder
                Rectangle { x: 10; anchors.verticalCenter: parent.verticalCenter; width: 12; height: 12; radius: 6; border.width: 2
                            border.color: parent.on ? Theme.c.accent : Theme.c.muted; color: parent.on ? Theme.c.accent : "transparent" }
                Text { id: pl; x: 28; anchors.verticalCenter: parent.verticalCenter; text: modelData.name; color: Theme.c.text
                       font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: parent.on ? Font.DemiBold : Font.Normal }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { sheet.from = modelData.id; Phone.current = modelData.id; sheet.to = [] } }
            }
        }
    }
    Row {
        width: parent.width; spacing: 10
        Text { width: 50; anchors.verticalCenter: parent.verticalCenter; text: qsTr("To"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        Flow {
            width: parent.width - 60; spacing: 6
            Repeater {
                model: sheet.to
                Rectangle {
                    required property var modelData
                    width: ct.implicitWidth + 30; height: 26; radius: Theme.c.square ? 0 : 13
                    color: win.soft("accent", 0.14)
                    Text { id: ct; x: 10; anchors.verticalCenter: parent.verticalCenter; text: modelData.name || modelData.number; color: Theme.c.text
                           font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    PathIcon { id: removeTo; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 2.4; path: G.x; color: Theme.c.muted
                               Accessible.role: Accessible.Button; Accessible.name: qsTr("Remove")
                               MouseArea { id: removeMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; onClicked: sheet.to = sheet.to.filter(x => x !== modelData) }
                               HoverTip { target: removeTo; hovered: removeMouse.containsMouse; text: qsTr("Remove") } }
                }
            }
            Field {
                id: field
                width: sheet.to.length && !sheet.iphone ? 200 : (sheet.to.length ? 0 : parent.width)
                visible: !(sheet.iphone && sheet.to.length)
                placeholder: qsTr("A name or a number")
                onEdited: { if (text.length >= 1) Phone.findNames(text); else sheet.found = [] }
                onAccepted: {
                    if (sheet.found.length) sheet.add(sheet.found[0])
                    else if (/^[+0-9 ()-]{3,}$/.test(text)) sheet.add({ name: "", number: text.trim() })
                }
            }
        }
    }
    // What matches
    Column {
        visible: sheet.found.length > 0 && field.text !== ""
        x: 60; width: parent.width - 60
        Repeater {
            model: sheet.found.slice(0, 6)
            Rectangle {
                required property var modelData
                width: parent.width; height: 40; radius: Theme.c.itemRadius
                color: fm.containsMouse ? Theme.c.hover : "transparent"
                Rectangle { x: 6; anchors.verticalCenter: parent.verticalCenter; width: 26; height: 26; radius: 13; color: win.hue(modelData.name)
                            Text { anchors.centerIn: parent; text: win.initials(modelData.name); color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold } }
                Column {
                    x: 42; anchors.verticalCenter: parent.verticalCenter
                    Text { text: modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text { text: modelData.number; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                }
                Text { anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                       text: qsTr("the phone’s names"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                MouseArea { id: fm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sheet.add(modelData) }
            }
        }
    }
    Rectangle {
        width: parent.width; height: 96
        radius: Theme.c.fieldRadius; color: Theme.c.fieldBg; border.width: words.activeFocus ? 2 : 1; border.color: words.activeFocus ? Theme.c.accent : Theme.c.fieldBorder
        TextEdit {
            id: words
            x: 10; y: 8; width: parent.width - 20; height: parent.height - 16; wrapMode: TextEdit.Wrap
            color: Theme.c.fieldText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); selectByMouse: true
            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Text message")
            Text { visible: !words.text; text: qsTr("Text message"); color: Theme.c.muted; font: words.font }
            SpellCheck { field: "phone/message"; place: qsTr("Phone’s messages"); app: "Phone" }
        }
    }
    Text {
        width: parent.width; wrapMode: Text.Wrap; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        text: sheet.iphone ? qsTr("Names come from the iPhone’s own contacts, matched as you type. From an iPhone you can write to one person at a time.")
                           : qsTr("Names come from the phone’s own contacts, matched as you type. Two or more people make a group text (MMS).")
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        FButton {
            id: cancelButton
            text: qsTr("Cancel"); onClicked: sheet.dismissed()
            HoverHandler { id: cancelButtonHover }
            HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; text: qsTr("Cancel") + " (Esc)" }
        }
        FButton {
            primary: true; text: qsTr("Send")
            enabled: words.text.trim() !== "" && (sheet.to.length > 0 || /^[+0-9 ()-]{3,}$/.test(field.text))
            onClicked: {
                const to = sheet.to.map(p => p.number)
                if (!to.length) to.push(field.text.trim())
                Phone.send(words.text.trim(), to)
                sheet.dismissed()
            }
        }
    }
}
