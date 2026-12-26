import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// "This box": the picked box's settings, made from the action's list of
// fields (catalog.cpp), saved as they change. With nothing picked: the
// workflow's name, its colour and what's worth knowing about it.
Item {
    id: ins
    required property var app
    readonly property var t: Theme.t
    readonly property var editor: Workflows.editor
    readonly property var sel: editor.selection
    readonly property bool has: sel.id !== undefined
    readonly property bool locked: editor.viewOnly

    function save(key, value) { if (ins.has) ins.editor.setSetting(ins.sel.id, key, value) }

    // A box's folder, chosen in Zirah's own picker
    QtObject {
        id: folderDialog
        property string key: ""
        property string currentFolder: ""
        function open() { Workflows.choose("box-folder", qsTr("Choose a folder"), true, false, currentFolder) }
    }
    Connections {
        target: Workflows
        function onChosen(purpose, paths) { if (purpose === "box-folder") ins.save(folderDialog.key, paths[0]) }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: body.height + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: body
            width: flick.width
            spacing: 11

            // ---- nothing picked: the workflow itself
            Column {
                visible: !ins.has
                width: parent.width
                spacing: 10
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Click a box to set it up here."); color: ins.t.sideMuted; font.pixelSize: Theme.fs(12); font.family: ins.t.font }
                Text { text: qsTr("Name"); color: ins.t.sideText; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: ins.t.font }
                Field {
                    id: nameField
                    width: parent.width
                    text: ins.editor.name
                    enabled: !ins.locked
                    onAccepted: ins.editor.setName(text)
                    Connections { target: nameField.input; function onEditingFinished() { ins.editor.setName(nameField.text) } }
                }
                Text { text: qsTr("Colour"); color: ins.t.sideText; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: ins.t.font }
                Flow {
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: ["#DB2777", "#EA580C", "#D97706", "#16A34A", "#0D9488", "#0F766E", "#0891B2", "#2563EB", "#4F46E5", "#7C3AED", "#64748B"]
                        delegate: Rectangle {
                            id: hueDot
                            required property string modelData
                            // Its name, for the tip and the screen reader
                            readonly property string name: ({ "#DB2777": qsTr("Pink"), "#EA580C": qsTr("Orange"), "#D97706": qsTr("Amber"),
                                                              "#16A34A": qsTr("Green"), "#0D9488": qsTr("Teal"), "#0F766E": qsTr("Dark teal"),
                                                              "#0891B2": qsTr("Cyan"), "#2563EB": qsTr("Blue"), "#4F46E5": qsTr("Indigo"),
                                                              "#7C3AED": qsTr("Purple"), "#64748B": qsTr("Grey", "colour") })[modelData] || ""
                            width: 22; height: 22
                            radius: Tokens.square ? 0 : 11
                            color: Tokens.mono ? Tokens.paper : modelData
                            border.width: ins.editor.hue === modelData ? 3 : (Tokens.mono ? 1 : 0)
                            border.color: Tokens.mono ? Tokens.ink : Qt.lighter(modelData, 1.6)
                            MouseArea { id: hueMouse; anchors.fill: parent; hoverEnabled: true; enabled: !ins.locked; onClicked: ins.editor.setHue(parent.modelData); cursorShape: Qt.PointingHandCursor }
                            HoverTip { target: hueDot; hovered: hueMouse.containsMouse; text: hueDot.name }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: name
                            Accessible.checked: ins.editor.hue === modelData
                        }
                    }
                }
                // If it starts again while it's still running (0.9.7)
                Text { text: qsTr("If it starts while it’s running"); color: ins.t.sideText; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: ins.t.font }
                Column {
                    width: parent.width
                    spacing: 2
                    Repeater {
                        model: [{ value: "queue", label: qsTr("Wait its turn"), sub: qsTr("Then run, one after the other") },
                                { value: "one", label: qsTr("Skip the new one"), sub: qsTr("The one running finishes") },
                                { value: "restart", label: qsTr("Start again"), sub: qsTr("Stop the one running; run the new one") }]
                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool on: modelData.value === (ins.editor.mode || "queue")
                            width: body.width; height: 38
                            radius: Tokens.square ? 0 : 6
                            color: on ? ins.t.selBg : "transparent"
                            Rectangle {
                                x: 6; y: 6
                                width: 14; height: 14; radius: 7
                                color: parent.on ? (Tokens.mono ? Tokens.ink : ins.t.accent) : "transparent"
                                border.width: parent.on ? 0 : 1.5; border.color: ins.t.sideMuted
                                Rectangle { anchors.centerIn: parent; visible: parent.parent.on; width: 5; height: 5; radius: 3; color: "#FFFFFF" }
                            }
                            Column {
                                x: 28; y: 4; width: parent.width - 32
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.label; color: parent.parent.on ? ins.t.selText : ins.t.sideText; font.pixelSize: Theme.fs(12); font.family: ins.t.font }
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.sub; color: ins.t.sideMuted; font.pixelSize: Theme.fs(10.5); font.family: ins.t.font }
                            }
                            MouseArea { anchors.fill: parent; enabled: !ins.locked; cursorShape: Qt.PointingHandCursor; onClicked: ins.editor.setMode(parent.modelData.value) }
                        }
                    }
                }
                Repeater {
                    model: ins.editor.problems
                    delegate: Row {
                        required property string modelData
                        width: body.width
                        spacing: 7
                        PathIcon { path: Icons.warn; size: 14; color: Tokens.toneInk("warn"); lineWidth: 2.2 }
                        Text { width: parent.width - 21; wrapMode: Text.Wrap; text: modelData; color: ins.t.sideText; font.pixelSize: Theme.fs(11.5); font.family: ins.t.font }
                    }
                }
            }

            // ---- a box
            Row {
                visible: ins.has
                spacing: 10
                FxIcon { visible: (ins.sel.fx || "") !== ""; iconId: ins.sel.fx || ""; size: 32 }
                Rectangle {
                    visible: (ins.sel.fx || "") === ""
                    width: 32; height: 32; radius: Tokens.square ? 0 : 8
                    color: ins.sel.isStart ? Tokens.deep(ins.editor.hue) : Tokens.squareBg("#64748B")
                    PathIcon { anchors.centerIn: parent; path: ins.sel.isStart ? Icons.starter((ins.editor.starters[0] || {}).kind || "start") : Icons.diamond; size: 18; color: ins.sel.isStart ? Tokens.deepInk : Tokens.squareInk("#64748B"); lineWidth: 2 }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: ins.sel.title || ""; color: ins.t.sideText; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold; font.family: ins.t.font }
                    Text { text: ins.sel.groupName || ""; color: ins.t.sideMuted; font.pixelSize: Theme.fs(11.5); font.family: ins.t.font }
                }
            }
            HazardStripes { visible: ins.has && ins.sel.advanced === true; width: parent.width; height: 6 }
            Text {
                visible: ins.has
                width: parent.width; wrapMode: Text.Wrap
                text: ins.sel.help || ""
                color: ins.t.sideMuted; font.pixelSize: Theme.fs(11.5); font.family: ins.t.font
            }
            // The start: what starts it
            Column {
                visible: ins.has && ins.sel.isStart === true
                width: parent.width
                spacing: 6
                Text { text: qsTr("What starts it"); color: ins.t.sideText; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: ins.t.font }
                Repeater {
                    model: ins.editor.starters
                    delegate: Row {
                        required property var modelData
                        spacing: 7
                        PathIcon { path: Icons.starter(modelData.kind); size: 15; color: ins.t.sideText }
                        Text { text: modelData.title + (modelData.line ? " · " + modelData.line : ""); color: ins.t.sideText; font.pixelSize: Theme.fs(12); font.family: ins.t.font; elide: Text.ElideRight; width: body.width - 22 }
                    }
                }
                PushButton { text: qsTr("Change what starts it…"); enabled: !ins.locked; property string command: "starters"; onClicked: ins.app.sheet = "starters" }
            }

            Repeater {
                model: ins.has ? ins.sel.fields : []
                delegate: Column {
                    id: fieldBox
                    required property var modelData
                    readonly property var f: modelData
                    visible: f.visible
                    width: body.width
                    spacing: 5
                    Text {
                        visible: fieldBox.f.type !== "toggle"
                        text: fieldBox.f.label
                        color: ins.t.sideText; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: ins.t.font
                    }
                    // number
                    Row {
                        visible: fieldBox.f.type === "number"
                        spacing: 7
                        Field {
                            id: num
                            width: 96
                            text: fieldBox.f.value !== undefined ? String(fieldBox.f.value) : ""
                            enabled: !ins.locked
                            function commit() {
                                let v = Number(text.replace(",", "."))
                                if (isNaN(v)) { text = String(fieldBox.f.value); return }
                                v = Math.max(fieldBox.f.min, Math.min(fieldBox.f.max, v))
                                ins.save(fieldBox.f.key, v)
                            }
                            onAccepted: commit()
                            Connections { target: num.input; function onEditingFinished() { num.commit() } }
                        }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: fieldBox.f.unit; color: ins.t.sideMuted; font.pixelSize: Theme.fs(12); font.family: ins.t.font }
                    }
                    // choice: a few as segments, more as a list
                    Segmented {
                        visible: fieldBox.f.type === "choice" && fieldBox.f.options.length <= 2
                        width: parent.width
                        enabled: !ins.locked
                        options: fieldBox.f.options
                        current: fieldBox.f.value
                        fontSize: 11.5
                        onPicked: (v) => ins.save(fieldBox.f.key, v)
                    }
                    Column {
                        visible: fieldBox.f.type === "choice" && fieldBox.f.options.length > 2
                        width: parent.width
                        spacing: 2
                        Repeater {
                            model: fieldBox.f.type === "choice" ? fieldBox.f.options : []
                            delegate: Rectangle {
                                required property var modelData
                                readonly property bool on: modelData.value === fieldBox.f.value
                                width: body.width; height: 26
                                radius: Tokens.square ? 0 : 6
                                color: on ? ins.t.selBg : "transparent"
                                Rectangle {
                                    x: 6; anchors.verticalCenter: parent.verticalCenter
                                    width: 14; height: 14; radius: 7
                                    color: parent.on ? (Tokens.mono ? Tokens.ink : ins.t.accent) : "transparent"
                                    border.width: parent.on ? 0 : 1.5; border.color: ins.t.sideMuted
                                    Rectangle { anchors.centerIn: parent; visible: parent.parent.on; width: 5; height: 5; radius: 3; color: "#FFFFFF" }
                                }
                                Text { x: 28; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: parent.on ? ins.t.selText : ins.t.sideText; font.pixelSize: Theme.fs(12); font.family: ins.t.font }
                                MouseArea { anchors.fill: parent; enabled: !ins.locked; onClicked: ins.save(fieldBox.f.key, parent.modelData.value) }
                            }
                        }
                    }
                    // toggle
                    Item {
                        visible: fieldBox.f.type === "toggle"
                        width: parent.width; height: 22
                        Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 44; elide: Text.ElideRight; text: fieldBox.f.label; color: ins.t.sideText; font.pixelSize: Theme.fs(12.5); font.family: ins.t.font }
                        Toggle {
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            checked: fieldBox.f.value === true
                            enabled: !ins.locked
                            name: fieldBox.f.label
                            onToggled: (on) => ins.save(fieldBox.f.key, on)
                        }
                    }
                    // folder
                    Row {
                        visible: fieldBox.f.type === "folder"
                        spacing: 6
                        Field {
                            id: folderField
                            width: body.width - pick.width - 6
                            text: fieldBox.f.value || ""
                            placeholder: qsTr("A folder")
                            enabled: !ins.locked
                            onAccepted: ins.save(fieldBox.f.key, text)
                            Connections { target: folderField.input; function onEditingFinished() { if (folderField.text !== (fieldBox.f.value || "")) ins.save(fieldBox.f.key, folderField.text) } }
                        }
                        PushButton {
                            id: pick
                            text: qsTr("Choose…")
                            enabled: !ins.locked
                            onClicked: { folderDialog.key = fieldBox.f.key; folderDialog.currentFolder = Workflows.folderPath(fieldBox.f.value || "~"); folderDialog.open() }
                        }
                    }
                    // text, words, a command, a time, a web address, an app
                    Field {
                        id: textField
                        visible: ["text", "command", "words", "time", "url", "app"].indexOf(fieldBox.f.type) >= 0
                                 || (fieldBox.f.type === "box" && Workflows.boxes.length === 0)
                        width: parent.width
                        mono: fieldBox.f.type === "command" || fieldBox.f.type === "url"
                        warn: fieldBox.f.type === "command"
                        placeholder: ({ time: "09:00", url: "https://", app: "org.zirah.Files", box: qsTr("The box’s name") })[fieldBox.f.type] || ""
                        text: fieldBox.f.value || ""
                        enabled: !ins.locked
                        onAccepted: ins.save(fieldBox.f.key, text)
                        Connections { target: textField.input; function onEditingFinished() { if (textField.text !== (fieldBox.f.value || "")) ins.save(fieldBox.f.key, textField.text) } }
                    }
                    // several lines
                    Rectangle {
                        visible: fieldBox.f.type === "lines"
                        width: parent.width; height: Math.max(58, linesEdit.contentHeight + 14)
                        radius: Math.min(ins.t.pRadius, 7)
                        color: Theme.c.sBg; border.width: 1; border.color: linesEdit.activeFocus ? ins.t.accent : Theme.c.sBorder
                        TextEdit {
                            id: linesEdit
                            x: 8; y: 7; width: parent.width - 16
                            wrapMode: TextEdit.Wrap
                            readOnly: ins.locked
                            selectByMouse: true
                            text: fieldBox.f.type === "lines" ? (fieldBox.f.value || "") : ""
                            color: Theme.c.sText; font.pixelSize: Theme.fs(12.5); font.family: ins.t.font
                            onActiveFocusChanged: if (!activeFocus && text !== (fieldBox.f.value || "")) ins.save(fieldBox.f.key, text)
                        }
                    }
                    // a box: Lockers' own Linux boxes
                    Flow {
                        visible: fieldBox.f.type === "box" && Workflows.boxes.length > 0
                        width: parent.width
                        spacing: 5
                        Component.onCompleted: if (fieldBox.f.type === "box") Workflows.refreshBoxes()
                        Repeater {
                            model: fieldBox.f.type === "box" ? Workflows.boxes : []
                            delegate: Rectangle {
                                required property var modelData
                                readonly property bool on: modelData.name === fieldBox.f.value
                                width: boxName.implicitWidth + 30; height: 26
                                radius: Tokens.square ? 0 : 6
                                color: on ? ins.t.selBg : "transparent"
                                border.width: 1; border.color: on ? (Tokens.mono ? Tokens.ink : ins.t.accent) : Theme.c.divider
                                PathIcon { x: 7; anchors.verticalCenter: parent.verticalCenter; path: Icons.box; size: 12; lineWidth: 2; color: parent.on ? ins.t.selText : ins.t.sideText }
                                Text { id: boxName; x: 23; anchors.verticalCenter: parent.verticalCenter; text: modelData.name; color: parent.on ? ins.t.selText : ins.t.sideText; font.pixelSize: Theme.fs(12); font.family: ins.t.font }
                                MouseArea { anchors.fill: parent; enabled: !ins.locked; cursorShape: Qt.PointingHandCursor; onClicked: ins.save(fieldBox.f.key, parent.modelData.name) }
                            }
                        }
                    }
                    Text {
                        visible: (fieldBox.f.hint || "") !== ""
                        width: parent.width; wrapMode: Text.Wrap
                        text: fieldBox.f.hint || ""
                        color: ins.t.sideMuted; font.pixelSize: Theme.fs(11); font.family: ins.t.font
                    }
                }
            }

            // If it doesn't work (0.9.7): try again, and the red plug
            Column {
                visible: ins.has && ins.sel.isStart !== true
                width: parent.width
                spacing: 6
                topPadding: 4
                Rectangle { width: parent.width; height: 1; color: Theme.c.divider }
                Text { text: qsTr("IF IT DOESN’T WORK"); color: ins.t.sideMuted; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.5; font.family: ins.t.font }
                Text { text: qsTr("Try again"); color: ins.t.sideText; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: ins.t.font }
                Segmented {
                    width: parent.width
                    enabled: !ins.locked
                    options: [{ value: 0, label: qsTr("No") }, { value: 1, label: qsTr("Once") }, { value: 3, label: qsTr("3 times") }]
                    current: ins.sel.tries || 0
                    fontSize: 11.5
                    onPicked: (v) => ins.save("tries", v)
                }
                Row {
                    visible: (ins.sel.tries || 0) > 0
                    spacing: 7
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("waiting"); color: ins.t.sideText; font.pixelSize: Theme.fs(12); font.family: ins.t.font }
                    Field {
                        id: waitField
                        width: 64
                        text: String(ins.sel.tryWait === undefined ? 10 : ins.sel.tryWait)
                        enabled: !ins.locked
                        function commit() {
                            const v = Number(text.replace(",", "."))
                            if (isNaN(v)) { text = String(ins.sel.tryWait === undefined ? 10 : ins.sel.tryWait); return }
                            ins.save("tryWait", Math.max(0, Math.min(3600, v)))
                        }
                        onAccepted: commit()
                        Connections { target: waitField.input; function onEditingFinished() { waitField.commit() } }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("seconds between"); color: ins.t.sideMuted; font.pixelSize: Theme.fs(12); font.family: ins.t.font }
                }
                Row {
                    width: parent.width
                    spacing: 7
                    Rectangle {
                        y: 2
                        width: 12; height: 12; radius: Tokens.square ? 0 : 6
                        color: Tokens.mono ? Tokens.paper : Tokens.bad
                        border.width: Tokens.mono ? 1.5 : 0; border.color: Tokens.ink
                    }
                    Text {
                        width: parent.width - 19; wrapMode: Text.Wrap
                        text: ins.sel.errWired ? qsTr("What didn’t work goes along the red plug, with why ({why}) and its code ({code}).")
                                               : qsTr("The run stops here. Or drag from the red plug under the box to say what happens then: a notice, another try, anything.")
                        color: ins.t.sideMuted; font.pixelSize: Theme.fs(11.5); font.family: ins.t.font
                    }
                }
            }

            // Plugs: what it takes and gives
            Column {
                visible: ins.has
                width: parent.width
                spacing: 5
                topPadding: 4
                Rectangle { width: parent.width; height: 1; color: Theme.c.divider }
                Text { text: qsTr("PLUGS"); color: ins.t.sideMuted; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.5; font.family: ins.t.font }
                Repeater {
                    model: ins.has ? [ins.sel.isStart ? null : { io: qsTr("In"), k: ins.sel.kindIn }, { io: qsTr("Out"), k: ins.sel.kindOut }].filter((x) => x) : []
                    delegate: Row {
                        required property var modelData
                        spacing: 7
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: Tokens.square ? 0 : 5; color: Tokens.kind(modelData.k); border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink }
                        Text { width: 30; text: modelData.io; color: ins.t.sideMuted; font.pixelSize: Theme.fs(12); font.family: ins.t.font }
                        Text { text: Tokens.kindName(modelData.k); color: ins.t.sideText; font.pixelSize: Theme.fs(12); font.family: ins.t.font }
                    }
                }
            }
            PushButton {
                id: takeOut
                visible: ins.has && ins.sel.isStart !== true && !ins.locked
                text: qsTr("Take this box out")
                property string command: "delete"
                onClicked: ins.editor.removeNode(ins.sel.id)
                HoverHandler { id: takeOutHover }
                HoverTip { target: takeOut; hovered: takeOutHover.hovered; commands: ins.app.commandList; command: takeOut.command; text: takeOut.text }
            }
        }
    }
}
