import QtQuick
import Zirah.Ui

// Find, Replace and Go to Line, as a bar under the menu bar instead of a
// dialog that covers the text. Escape closes it.
Item {
    id: bar
    property string mode: ""              // "", "find", "replace", "goto"
    property alias needle: findInputField.text
    property alias replacement: replaceField.text
    property bool matchCase: false
    property string info: ""              // "3 of 12", "Not found"
    property int lines: 1
    signal findNext()
    signal findPrevious()
    signal replaceOne()
    signal replaceAll()
    signal goToLine(int line)
    signal closeRequested()
    signal needleEdited()
    readonly property var t: Theme.t
    visible: mode !== ""
    height: visible ? (mode === "replace" ? 72 : 40) : 0

    function show(newMode, seed) {
        mode = newMode
        if (newMode === "goto") {
            Qt.callLater(() => { lineField.text = ""; lineField.input.forceActiveFocus() })
            return
        }
        if (seed) findInputField.text = seed
        Qt.callLater(() => {
            if (newMode === "replace" && findInputField.text !== "") replaceField.input.forceActiveFocus()
            else { findInputField.input.forceActiveFocus(); findInputField.input.selectAll() }
        })
    }

    Rectangle { anchors.fill: parent; color: bar.t.sideSolid }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.t.toolBorder }

    component Field: Rectangle {
        id: field
        property alias input: ti
        property alias text: ti.text
        property string hint: ""
        signal accepted()
        signal shiftAccepted()
        height: 28
        radius: bar.t.appRadius > 0 ? 5 : 0
        color: bar.t.toolInputBg
        border.width: bar.t.toolInputBorder === "transparent" || bar.t.toolInputInset ? 0 : 1
        border.color: ti.activeFocus ? bar.t.accent : bar.t.toolInputBorder
        Item {
            visible: bar.t.toolInputInset
            anchors.fill: parent
            Rectangle { width: parent.width; height: 2; color: "#5E6373" }
            Rectangle { width: 2; height: parent.height; color: "#5E6373" }
            Rectangle { y: parent.height - 2; width: parent.width; height: 2; color: "#E6E8EE" }
            Rectangle { x: parent.width - 2; width: 2; height: parent.height; color: "#E6E8EE" }
        }
        TextInput {
            id: ti
            x: 8; width: parent.width - 16; height: parent.height
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            activeFocusOnTab: true   // Tab moves between Find and Replace
            color: bar.t.toolInputText; selectionColor: bar.t.accent; selectedTextColor: bar.t.onAccent
            font.family: bar.t.font; font.pixelSize: Theme.fs(13)
            Accessible.name: field.hint
            Keys.onReturnPressed: (e) => { if (e.modifiers & Qt.ShiftModifier) field.shiftAccepted(); else field.accepted() }
            Keys.onEnterPressed: (e) => { if (e.modifiers & Qt.ShiftModifier) field.shiftAccepted(); else field.accepted() }
            Keys.onEscapePressed: bar.closeRequested()
            Text {
                visible: !ti.text
                anchors.verticalCenter: parent.verticalCenter
                text: field.hint
                color: bar.t.toolInputText; opacity: 0.5
                font: ti.font
            }
        }
    }

    component BarButton: Rectangle {
        id: b
        property string text: ""
        property string icon: ""
        property bool checked: false
        property bool enabled: true
        property string command: ""      // its command in the window's list: the tip names its keys
        property string key: ""          // or a key of the bar's own
        signal clicked()
        width: icon ? 28 : label.implicitWidth + 18; height: 28
        radius: bar.t.appRadius > 0 ? 5 : 0
        color: checked ? bar.t.cSelBg : (m.containsMouse && enabled ? bar.t.sideHover : "transparent")
        border.width: bar.t.appRadius === 0 ? 1 : 0
        border.color: bar.t.sideBorder
        opacity: enabled ? 1 : 0.45
        Accessible.role: Accessible.Button
        Accessible.name: text || icon
        Text {
            id: label
            visible: !b.icon
            anchors.centerIn: parent
            text: b.text
            color: b.checked ? bar.t.cSelText : bar.t.sideText
            font.family: bar.t.font; font.pixelSize: Theme.fs(12)
        }
        PathIcon { visible: !!b.icon; anchors.centerIn: parent; size: 16; lineWidth: 2.2; path: b.icon; color: bar.t.sideText }
        MouseArea { id: m; anchors.fill: parent; hoverEnabled: true; enabled: b.enabled; onClicked: b.clicked() }
        // An icon's words, or a worded button's keys
        HoverTip {
            target: b; hovered: m.containsMouse && (!!b.icon || b.command !== "" || b.key !== "")
            command: b.command; text: b.key !== "" ? b.text + " (" + b.key + ")" : b.text
        }
    }

    // Find / Replace
    Column {
        visible: bar.mode === "find" || bar.mode === "replace"
        x: 12; y: 6
        width: parent.width - 24
        spacing: 6
        Row {
            spacing: 6
            Field {
                id: findInputField
                width: Math.max(110, Math.min(320, bar.width - 330))
                hint: qsTr("Find")
                onAccepted: bar.findNext()
                onShiftAccepted: bar.findPrevious()
                onTextChanged: bar.needleEdited()
            }
            BarButton { icon: "M6 15l6-6l6 6"; text: qsTr("Previous"); command: "findPrevious"; enabled: bar.needle !== ""; onClicked: bar.findPrevious() }
            BarButton { icon: "M6 9l6 6l6-6"; text: qsTr("Next"); command: "findNext"; enabled: bar.needle !== ""; onClicked: bar.findNext() }
            BarButton { text: qsTr("Match Case"); checked: bar.matchCase; onClicked: { bar.matchCase = !bar.matchCase; bar.needleEdited() } }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                // (up to Close at the end, cut short before it in a narrow window)
                width: Math.max(0, bar.width - 12 - x - 52)
                elide: Text.ElideRight
                leftPadding: 4
                text: bar.info
                color: bar.t.sideMuted; font.family: bar.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Row {
            visible: bar.mode === "replace"
            spacing: 6
            Field {
                id: replaceField
                width: findInputField.width
                hint: qsTr("Replace with")
                onAccepted: bar.replaceOne()
            }
            BarButton { text: qsTr("Replace"); enabled: bar.needle !== ""; onClicked: bar.replaceOne() }
            BarButton { text: qsTr("Replace All"); enabled: bar.needle !== ""; onClicked: bar.replaceAll() }
        }
    }

    // Go to line
    Row {
        visible: bar.mode === "goto"
        x: 12; anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Go to line")
            color: bar.t.sideText; font.family: bar.t.font; font.pixelSize: Theme.fs(13)
        }
        Field {
            id: lineField
            width: 90
            hint: "1–" + bar.lines
            onAccepted: { const n = parseInt(text); if (n > 0) bar.goToLine(Math.min(n, bar.lines)) }
            Component.onCompleted: lineField.input.validator = lineValidator
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("of %1").arg(bar.lines)
            color: bar.t.sideMuted; font.family: bar.t.font; font.pixelSize: Theme.fs(12)
        }
        BarButton { text: qsTr("Go"); onClicked: lineField.accepted() }
    }
    NumberValidator { id: lineValidator; bottom: 1 }

    BarButton {
        anchors.right: parent.right; anchors.rightMargin: 12
        y: 6
        icon: "M6 6L18 18 M18 6L6 18"
        text: qsTr("Close")
        key: "Esc"
        onClicked: bar.closeRequested()
    }
}
