import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// "Which box should this link go to?" (0.9.7, the board "Doors for Linux
// boxes", step "Two boxes"): a link of a box app's own kind came back
// (quillmate://…, from the browser) and more than one Linux box has that app,
// with none or both having opened a sign-in page in the last 10 minutes. So
// Zirah asks, over a shade, rather than guess: a sign-in code must not go to
// the wrong box. The link shows without its code. Clicks only, never the
// keyboard, like the security questions; it goes by itself after 2 minutes
// (zirah-box-doors), and then nothing opens.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: Screen.width
    height: Screen.height
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property bool square: t.popRadius === 0
    readonly property var q: SignIns.which
    readonly property bool asking: (q.id || "") !== ""
    readonly property var boxes: q.boxes || []
    property string chosen: ""
    // (from q itself: when q changes first, "boxes" may not be worked out yet)
    onQChanged: chosen = (q.boxes || []).length > 0 ? q.boxes[0].box : ""

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorBottom | Layer.AnchorLeft | Layer.AnchorRight, -1, Layer.KeyboardNone, "zirah-box-link")
        place()
        presence.ready = true
    }
    // Made when the first question comes (MainParts.qml), on the screen while one waits
    Presence { id: presence; window: win; shown: win.asking }
    onAskingChanged: place()
    function place() {
        // The shade takes the clicks too: nothing behind it is clicked by mistake
        if (asking) Layer.setInputRect(win, 0, 0, win.width, win.height)
        else Layer.setInputRect(win, 0, 0, 1, 1)
        repaint.kick()
    }
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    Rectangle {
        anchors.fill: parent
        color: win.mono ? Qt.rgba(1, 1, 1, 0.55) : win.t.dark ? Qt.rgba(0, 0, 0, 0.45) : Qt.rgba(0.06, 0.09, 0.16, 0.28)
        opacity: win.asking ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.dur } }
        MouseArea { anchors.fill: parent }
    }

    Glass {
        id: card
        kind: "menu"
        width: 500
        height: body.implicitHeight + 44
        anchors.centerIn: parent
        opacity: win.asking ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.dur } }
        Accessible.role: Accessible.AlertMessage
        Accessible.name: heading.text

        Column {
            id: body
            x: 24; y: 22
            width: parent.width - 48
            spacing: 14
            Row {
                spacing: 12
                width: parent.width
                PathIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 22; lineWidth: 2.2
                    path: "M9 14l-4-4 4-4 M5 10h9a5 5 0 0 1 0 10h-1"
                    color: win.mono ? "#000000" : win.t.dark ? "#93C5FD" : win.t.accent
                }
                Text {
                    textFormat: Text.PlainText
                    id: heading
                    width: parent.width - 34; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap
                    text: qsTr("Which box should this link go to?")
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                }
            }
            Text {
                textFormat: Text.PlainText
                width: parent.width; wrapMode: Text.Wrap
                text: win.q.reason === "both"
                      ? qsTr("%n of your Linux boxes have %1, and each opened a sign-in page in the last 10 minutes.", "", win.boxes.length).arg(win.q.app || "")
                      : qsTr("%n of your Linux boxes have %1, and none opened a sign-in page in the last 10 minutes.", "", win.boxes.length).arg(win.q.app || "")
                color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.1
            }
            Rectangle {
                width: parent.width; height: shown.implicitHeight + 16
                radius: win.square ? 0 : 6
                color: win.mono ? "#FFFFFF" : win.t.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0.06, 0.09, 0.16, 0.05)
                border.width: 1; border.color: win.mono ? "#000000" : win.t.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0.06, 0.09, 0.16, 0.1)
                Text {
                    textFormat: Text.PlainText
                    id: shown
                    x: 10; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 20
                    elide: Text.ElideRight
                    text: win.q.shown || ""
                    color: win.t.muted; font.family: win.t.monoFont; font.pixelSize: Theme.fs(12)
                }
            }
            Flow {
                width: parent.width
                spacing: 10
                Repeater {
                    model: win.boxes
                    delegate: Rectangle {
                        id: choice
                        required property var modelData
                        readonly property bool on: win.chosen === modelData.box
                        width: win.boxes.length === 2 ? (body.width - 10) / 2 : body.width
                        height: 68
                        radius: win.square ? 0 : 10
                        color: on ? (win.mono ? "#E5E5E5" : Qt.alpha(win.t.accent, win.t.dark ? 0.22 : 0.10)) : (win.mono ? "#FFFFFF" : win.t.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(1, 1, 1, 0.7))
                        border.width: on ? 2 : 1
                        border.color: on ? (win.mono || win.classic ? "#000000" : win.t.accent) : (win.mono ? "#000000" : win.t.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0.06, 0.09, 0.16, 0.12))
                        Row {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            spacing: 12
                            BoxBadge { size: 40; letter: choice.modelData.letter || "?"; hue: choice.modelData.hue || "#64748B"; anchors.verticalCenter: parent.verticalCenter }
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                Text { textFormat: Text.PlainText; width: choice.width - 80; elide: Text.ElideRight; text: SignIns.title(choice.modelData.box); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                                Text { textFormat: Text.PlainText; width: choice.width - 80; elide: Text.ElideRight; text: choice.modelData.system || ""; color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                            }
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.chosen = choice.modelData.box }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: SignIns.title(modelData.box)
                        Accessible.checked: on
                    }
                }
            }
            Item {
                width: parent.width; height: openIt.implicitHeight
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { text: qsTr("Don’t open it"); fontSize: 12.5; padding: 14; onClicked: SignIns.answer(win.q.id, "") }
                    PushButton {
                        id: openIt
                        primary: true
                        enabled: win.chosen !== ""
                        fontSize: 12.5; padding: 14
                        text: qsTr("Open in %1").arg(SignIns.title(win.chosen))
                        onClicked: SignIns.answer(win.q.id, win.chosen)
                    }
                }
            }
        }
    }
}
