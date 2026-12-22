import QtQuick
import Zirah.Ui
import Zirah.Clocks

// A new timer or changing one: a name and how long (hours, minutes, seconds,
// or one of the quick lengths); "Start now" saves it and starts it.
Item {
    id: sheet
    visible: false
    readonly property var t: Theme.t
    property var editing: null
    property string name: ""
    property int h: 0
    property int m: 5
    property int s: 0
    readonly property int total: h * 3600 + m * 60 + s
    function open(x) {
        editing = x
        name = x ? x.name : ""
        const secs = x ? x.seconds : 300
        h = Math.floor(secs / 3600); m = Math.floor(secs % 3600 / 60); s = secs % 60
        visible = true
        nameField.input.forceActiveFocus()
    }
    function close() { visible = false }
    // Delete (the sheet's button, and Timer › Delete Timer)
    function remove() {
        if (!editing) return
        Clocks.send("timer", { timerId: editing.id, action: "delete" })
        close()
    }
    function save(start) {
        if (total <= 0) return
        const tm = { name: name.trim() || qsTr("Timer"), seconds: total }
        if (editing) tm.id = editing.id
        Clocks.send("saveTimer", { timer: tm, start: start })
        close()
    }
    Keys.onEscapePressed: close()
    Rectangle { anchors.fill: parent; color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : (Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)); MouseArea { anchors.fill: parent; onClicked: sheet.close() } }
    Glass {
        id: box
        kind: "menu"
        anchors.centerIn: parent
        width: 500
        height: body.implicitHeight + 36
        MouseArea { anchors.fill: parent }
        Column {
            id: body
            x: 22; y: 18; width: box.width - 44
            spacing: 14
            Text { text: sheet.editing ? qsTr("Change the timer") : qsTr("New timer"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
            Field {
                id: nameField
                width: parent.width; height: 32
                text: sheet.name
                placeholder: qsTr("Pasta, Laundry, Break…")
                name: qsTr("Name")
                onEdited: sheet.name = text
                onAccepted: sheet.save(true)
            }
            Row {
                spacing: 8
                Repeater {
                    model: [{ key: "h", label: qsTr("h"), top: 99 }, { key: "m", label: qsTr("min"), top: 59 }, { key: "s", label: qsTr("s"), top: 59 }]
                    delegate: Row {
                        id: unit
                        required property var modelData
                        spacing: 6
                        Rectangle {
                            width: 66; height: 54
                            radius: Look.square ? 0 : 9
                            color: Look.mono ? Look.paper : (Look.dark ? Qt.rgba(1, 1, 1, 0.06) : "#FFFFFF")
                            border.width: input.activeFocus ? 2 : 1
                            border.color: input.activeFocus ? Look.accentFill : Look.cardBorder
                            TextInput {
                                id: input
                                anchors.centerIn: parent
                                width: parent.width - 8
                                horizontalAlignment: Text.AlignHCenter
                                // (not bound to text: "2" would turn into "02" with no room for the next digit)
                                readonly property int value: sheet[unit.modelData.key]
                                onValueChanged: if (parseInt(text, 10) !== value) text = Look.two(value)
                                Component.onCompleted: text = Look.two(value)
                                activeFocusOnTab: true
                                maximumLength: 2
                                validator: NumberValidator { bottom: 0; top: unit.modelData.top }
                                color: Theme.c.text; selectionColor: Look.accentFill; selectedTextColor: "#FFFFFF"
                                font.family: sheet.t.font; font.pixelSize: Theme.fs(30); font.weight: Font.DemiBold
                                font.features: { "tnum": 1 }
                                Accessible.name: unit.modelData.label
                                onActiveFocusChanged: if (activeFocus) selectAll()
                                onTextEdited: { const v = parseInt(text, 10); if (!isNaN(v)) sheet[unit.modelData.key] = v }
                                onEditingFinished: text = Look.two(value)
                                Keys.onUpPressed: sheet[unit.modelData.key] = Math.min(unit.modelData.top, sheet[unit.modelData.key] + 1)
                                Keys.onDownPressed: sheet[unit.modelData.key] = Math.max(0, sheet[unit.modelData.key] - 1)
                                Keys.onReturnPressed: sheet.save(true)
                            }
                            // A click picks the whole number, so typing replaces it
                            MouseArea { anchors.fill: parent; cursorShape: Qt.IBeamCursor; onPressed: { input.forceActiveFocus(); input.selectAll() } }
                            WheelHandler {
                                // Qt on Wayland reports every wheel as a touchpad's. One step per notch
                                // (120 of angleDelta, as Qt's spin boxes count): a touchpad sends many small events
                                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                property real notches: 0
                                onWheel: (ev) => {
                                    notches += ev.angleDelta.y !== 0 ? ev.angleDelta.y : ev.pixelDelta.y * 2.4
                                    while (Math.abs(notches) >= 120) {
                                        const s = notches > 0 ? 1 : -1
                                        notches -= s * 120
                                        sheet[unit.modelData.key] = Math.max(0, Math.min(unit.modelData.top, sheet[unit.modelData.key] + s))
                                    }
                                }
                            }
                        }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: unit.modelData.label; color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
                    }
                }
            }
            Flow {
                width: parent.width; spacing: 6
                Repeater {
                    model: [60, 180, 300, 600, 900, 1800, 3600]
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool on: sheet.total === modelData
                        width: qt.implicitWidth + 18; height: 26
                        radius: Look.square ? 0 : 13
                        color: on ? Look.accentFill : Look.tone("none").soft
                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        Text { id: qt; anchors.centerIn: parent; text: modelData >= 3600 ? qsTr("1 hour") : qsTr("%1 min").arg(modelData / 60); color: parent.on ? (Look.mono ? Look.paper : "#FFFFFF") : Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { sheet.h = Math.floor(modelData / 3600); sheet.m = Math.floor(modelData % 3600 / 60); sheet.s = 0 } }
                    }
                }
            }
            Item {
                width: parent.width; height: 32
                IconBtn {
                    visible: !!sheet.editing
                    danger: true; icon: "trash"; text: qsTr("Delete")
                    onClicked: sheet.remove()
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    IconBtn { text: qsTr("Cancel"); onClicked: sheet.close() }
                    IconBtn { text: qsTr("Save"); enabled: sheet.total > 0; onClicked: sheet.save(false) }
                    IconBtn { primary: true; icon: "play"; text: qsTr("Start now"); enabled: sheet.total > 0; onClicked: sheet.save(true) }
                }
            }
        }
    }
}
