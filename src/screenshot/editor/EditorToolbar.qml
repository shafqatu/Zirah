import QtQuick
import Zirah.Ui
import Zirah.Draw
import "EditorIcons.js" as EIcons

// The toolbar under the title, as in the design: the marks' colour and
// width (plus fill and hand-drawn style for shapes, and shape recognition
// for the pen), undo and redo; then what to do with the picture: Copy text,
// Pin, Copy, Send and Save. In a narrow window the labels go.
Rectangle {
    id: bar
    required property var editor
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property DrawCanvas canvas: editor.canvas
    // The settings follow the selected mark, else the tool
    readonly property string kind: canvas.selectedKind !== "" ? canvas.selectedKind : canvas.tool
    readonly property bool marking: !editor.ocrOn
    readonly property bool compact: width < 1120
    implicitHeight: 50
    color: t.cBg
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.c.divider }

    component Sep: Rectangle {
        width: 1; height: 24
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        color: bar.c.divider
    }

    Row {
        id: left
        x: 14
        height: parent.height - 1
        spacing: 10
        ColourSwatches {
            anchors.verticalCenter: parent.verticalCenter
            current: bar.canvas.color
            enabled: bar.marking && DrawIcons.takesColour(bar.kind)
            onPicked: (colour) => { bar.canvas.color = colour; bar.canvas.forceActiveFocus() }
        }
        Sep {}
        WidthPicker {
            anchors.verticalCenter: parent.verticalCenter
            current: bar.canvas.lineWidth
            enabled: bar.marking && bar.kind !== "spotlight" && bar.kind !== "crop"
            onPicked: (value) => { bar.canvas.lineWidth = value; bar.canvas.forceActiveFocus() }
        }
        FillPicker {
            anchors.verticalCenter: parent.verticalCenter
            visible: bar.marking && DrawIcons.fills(bar.kind)
            current: bar.canvas.fill
            onPicked: (value) => { bar.canvas.fill = value; bar.canvas.forceActiveFocus() }
        }
        StylePicker {
            anchors.verticalCenter: parent.verticalCenter
            visible: bar.marking && (DrawIcons.styles(bar.kind) || bar.kind === "pen")
            current: bar.canvas.style
            onPicked: (value) => { bar.canvas.style = value; bar.canvas.forceActiveFocus() }
        }
        IconButton {
            command: "recogniseShapes"
            anchors.verticalCenter: parent.verticalCenter
            visible: bar.marking && bar.kind === "pen"
            icon: DrawIcons.icons.shapes
            tip: bar.canvas.shapeDetection ? qsTr("Recognise shapes: on") : qsTr("Recognise shapes: off")
            checked: bar.canvas.shapeDetection
            onClicked: bar.editor.run(command)
        }
        Sep {}
        IconButton {
            command: "undo"
            anchors.verticalCenter: parent.verticalCenter
            icon: DrawIcons.icons.undo
            tip: bar.editor.tip(command)
            enabled: bar.marking && bar.editor.document.canUndo
            onClicked: bar.editor.run(command)
        }
        IconButton {
            command: "redo"
            anchors.verticalCenter: parent.verticalCenter
            icon: DrawIcons.icons.redo
            tip: bar.editor.tip(command)
            enabled: bar.marking && bar.editor.document.canRedo
            onClicked: bar.editor.run(command)
        }
    }

    Row {
        id: right
        anchors.right: parent.right; anchors.rightMargin: 14
        height: parent.height - 1
        spacing: 10
        IconButton {
            command: "ocr"
            anchors.verticalCenter: parent.verticalCenter
            icon: EIcons.copyText
            text: bar.compact ? "" : qsTr("Copy text")
            tip: qsTr("Copy text")
            checked: bar.editor.ocrOn
            enabled: bar.editor.loaded
            onClicked: bar.editor.run(command)
        }
        IconButton {
            command: bar.editor.hasApp ? "pin" : ""
            anchors.verticalCenter: parent.verticalCenter
            visible: bar.editor.hasApp
            icon: EIcons.pin
            text: bar.compact ? "" : qsTr("Pin")
            tip: qsTr("Pin on top of every window")
            enabled: bar.editor.loaded
            onClicked: bar.editor.run("pin")
        }
        IconButton {
            command: "copy"
            anchors.verticalCenter: parent.verticalCenter
            icon: EIcons.copy
            text: bar.compact ? "" : qsTr("Copy")
            tip: bar.editor.ocrOn ? qsTr("Copy the text") : qsTr("Copy the picture")
            enabled: bar.editor.loaded
            onClicked: bar.editor.run(command)
        }
        IconButton {
            id: send
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Send")
            menu: true
            enabled: bar.editor.loaded
            onClicked: bar.editor.openSendMenu(send)
        }
        PushButton {
            id: saveButton
            property string command: "save"
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Save")
            primary: true
            padding: 18
            enabled: bar.editor.loaded
            onClicked: bar.editor.run("save")
            HoverHandler { id: saveHover }
            HoverTip { target: saveButton; hovered: saveHover.hovered; command: saveButton.command; text: saveButton.text }
        }
    }
}
