import QtQuick
import Zirah.Ui

// A sheet over the window (New password, Export, Import): a title and a line
// on what it does, its blocks, then a footnote with Cancel and the action.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 60
    property string title: ""
    property string intro: ""
    property string foot: ""
    property string action: qsTr("Save")
    property bool actionEnabled: true
    property bool busy: false
    property string problem: ""
    default property alias content: body.data
    property alias leading: leadingSlot.data
    signal accepted()
    signal closed()
    readonly property var t: Theme.t
    readonly property var c: Theme.c

    function show() {
        problem = ""
        busy = false
        visible = true
        flick.contentY = 0
        card.forceActiveFocus()
    }
    function close() {
        if (!visible) return
        visible = false
        busy = false
        closed()
    }
    function accept() { if (actionEnabled && !busy) accepted() }

    Rectangle {
        anchors.fill: parent
        color: sheet.t.ovBg
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }   // modal
    }

    Glass {
        id: card
        kind: "menu"
        x: Math.round((parent.width - width) / 2)
        y: Math.min(40, Math.max(10, (parent.height - height) / 2))
        width: Math.min(560, parent.width - 40)
        height: Math.min(column.implicitHeight + 44, parent.height - 60)
        focus: true
        Accessible.role: Accessible.Dialog
        Accessible.name: sheet.title
        Keys.onEscapePressed: if (!sheet.busy) sheet.close()

        Flickable {
            id: flick
            x: 24; y: 22
            width: parent.width - 48; height: parent.height - 44
            clip: contentHeight > height
            contentWidth: width
            contentHeight: column.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            interactive: false
            WheelHandler {
                // Qt on Wayland reports every wheel as a touchpad's
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                enabled: flick.contentHeight > flick.height
                onWheel: (e) => {
                    const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                    flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
                }
            }

            Column {
                id: column
                width: flick.width
                spacing: 12
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: sheet.title
                    color: sheet.t.text
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Text {
                    visible: text !== ""
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: sheet.intro
                    color: sheet.t.muted
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(13)
                    lineHeight: 1.2
                }
                Column {
                    id: body
                    width: parent.width
                    spacing: 12
                }
                Text {
                    visible: sheet.problem !== ""
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: sheet.problem
                    color: sheet.t.danger
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
                Item {
                    width: parent.width
                    height: Math.max(36, footText.implicitHeight)
                    Item {
                        id: leadingSlot
                        anchors.left: parent.left; anchors.top: parent.top; anchors.topMargin: 4
                        // As wide as what's shown in it (childrenRect counts hidden ones too)
                        width: {
                            let w = 0
                            for (const k of children) if (k.visible) w = Math.max(w, k.x + k.width)
                            return w
                        }
                        height: 32
                    }
                    Text {
                        id: footText
                        anchors.left: leadingSlot.width > 0 ? leadingSlot.right : parent.left
                        anchors.leftMargin: leadingSlot.width > 0 ? 12 : 0
                        anchors.right: buttons.left; anchors.rightMargin: 12
                        anchors.verticalCenter: buttons.verticalCenter
                        wrapMode: Text.Wrap
                        text: sheet.busy ? qsTr("Waiting for the keyring…") : sheet.foot
                        color: sheet.t.muted
                        font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                        lineHeight: 1.15
                    }
                    Row {
                        id: buttons
                        anchors.right: parent.right
                        y: 4
                        spacing: 8
                        PushButton { implicitHeight: 32; padding: 16; text: qsTr("Cancel"); enabled: !sheet.busy; onClicked: sheet.close() }
                        PushButton {
                            implicitHeight: 32; padding: 16
                            primary: true
                            text: sheet.action
                            enabled: sheet.actionEnabled && !sheet.busy
                            onClicked: sheet.accept()
                        }
                    }
                }
            }
        }
    }
}
