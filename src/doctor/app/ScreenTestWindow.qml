import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Doctor

// The screen test (the repair shop's Hardware page): the whole screen in one
// plain colour, then the next (a click, Space or →), so a dot that stays the
// wrong colour shows. Then the shop says what it saw: Hardware.screenDone.
Window {
    id: win
    visible: false
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Screen test")
    signal finished()
    readonly property var colours: ["#000000", "#FFFFFF", "#FF0000", "#00FF00", "#0000FF", "#808080"]
    readonly property var names: [qsTr("Black"), qsTr("White"), qsTr("Red"), qsTr("Green"), qsTr("Blue"), qsTr("Gray")]
    property int step: 0
    property bool asking: false
    property bool answered: false
    color: asking ? "#000000" : colours[Math.min(step, colours.length - 1)]

    function open() {
        step = 0; asking = false; answered = false
        visibility = Window.FullScreen
        raise(); requestActivate()
        hint.shown = true
        hintTimer.restart()
        keysHere.forceActiveFocus()
    }
    function next() {
        if (asking) return
        if (step + 1 < colours.length) step += 1
        else asking = true
    }
    function answer(dead) {
        Hardware.screenDone(dead, Math.round(win.width * Screen.devicePixelRatio), Math.round(win.height * Screen.devicePixelRatio))
        answered = true
        close()
    }
    onClosing: if (!answered) Qt.callLater(win.finished)
    onVisibleChanged: if (!visible && answered) win.finished()

    Item {
        id: keysHere
        anchors.fill: parent
        focus: true
        Keys.onPressed: (event) => {
            if (win.asking) return
            if (event.key === Qt.Key_Escape) { win.asking = true; event.accepted = true }
            else if (event.key === Qt.Key_Space || event.key === Qt.Key_Right || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) { win.next(); event.accepted = true }
            else if (event.key === Qt.Key_Left && win.step > 0) { win.step -= 1; event.accepted = true }
        }
        MouseArea {
            anchors.fill: parent
            enabled: !win.asking
            cursorShape: Qt.BlankCursor
            hoverEnabled: true
            onClicked: win.next()
        }
    }

    // How it goes, for the first few seconds
    Timer { id: hintTimer; interval: 3500; onTriggered: hint.shown = false }
    Rectangle {
        id: hint
        property bool shown: false
        visible: opacity > 0 && !win.asking
        opacity: shown ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.reduceMotion ? 0 : 400 } }
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: 48
        width: hintText.implicitWidth + 32; height: hintText.implicitHeight + 18
        radius: DoctorLook.square ? 0 : 10
        color: Qt.rgba(0, 0, 0, 0.7)
        Text {
            id: hintText
            anchors.centerIn: parent
            text: qsTr("%1 of %2: %3. Click or press Space for the next colour, Esc to end.").arg(win.step + 1).arg(win.colours.length).arg(win.names[win.step])
            color: "#FFFFFF"
            font.family: Theme.t.font; font.pixelSize: Theme.fs(14)
        }
    }

    // What did the shop see?
    Glass {
        visible: win.asking
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(520, parent.width - 40)
        height: askColumn.height + 44
        Accessible.role: Accessible.Dialog
        Accessible.name: askTitle.text
        Column {
            id: askColumn
            x: 22; y: 22
            width: parent.width - 44
            spacing: 14
            Text {
                id: askTitle
                width: parent.width
                text: qsTr("Did any dot stay the wrong colour?")
                wrapMode: Text.Wrap
                color: Theme.t.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
                Accessible.role: Accessible.Heading
            }
            Text {
                width: parent.width
                text: qsTr("A dead pixel stays black, white or one colour whatever the screen shows. Look closely: it’s one dot.")
                wrapMode: Text.Wrap
                color: Theme.t.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
            Flow {
                width: parent.width
                spacing: 8
                layoutDirection: Qt.RightToLeft
                PushButton { text: qsTr("No dead pixels"); primary: true; onClicked: win.answer(false) }
                PushButton { text: qsTr("I saw some"); onClicked: win.answer(true) }
                PushButton { text: qsTr("Show the colours again"); onClicked: { win.step = 0; win.asking = false; hint.shown = true; hintTimer.restart(); keysHere.forceActiveFocus() } }
            }
        }
    }
}
