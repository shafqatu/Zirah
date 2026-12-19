import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.Shell

// The screen reader's speech panel (canvas board AccessibilityMore, step
// "Screen reader"): what Orca is saying, for people who see too — the focus
// ("Send, button.") and what it said after it, a moving wave while it talks,
// and two key hints. Deep violet in every theme (black in Mono). Bottom
// centre, above the dock; it never takes the keyboard or the pointer, and
// shows only while the reader runs (Control Panel can turn it off).
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: 680
    height: 120
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property bool shown: Reader.state === "on" && Reader.panel && Reader.heading !== ""

    Component.onCompleted: {
        // Above the dock (its tiles and gap), centred
        Layer.setup(win, Layer.Overlay, Layer.AnchorBottom, -1, Layer.KeyboardNone, "ferrix-screenreader", 0, 0, 88, 0)
        Layer.setInputRect(win, 0, 0, 1, 1)
        presence.ready = true
    }
    // Made when the screen reader is first on (MainParts.qml), on the screen while it speaks
    Presence { id: presence; window: win; shown: win.shown }
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
    Connections { target: Reader; function onSpokenChanged() { repaint.kick() } function onStateChanged() { repaint.kick() } }

    Rectangle {
        id: card
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: 8
        width: 660
        height: Math.max(72, row.implicitHeight + 28)
        opacity: win.shown ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.dur } }
        radius: win.square ? 0 : 14
        color: win.mono ? "#000000" : Qt.rgba(30 / 255, 27 / 255, 75 / 255, 0.93)
        border.width: win.mono ? 2 : 1
        border.color: win.mono ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.18)
        Accessible.role: Accessible.StatusBar
        Accessible.name: qsTr("Screen reader is saying: %1").arg(Reader.heading)
        // Mono's hard shadow
        Rectangle { visible: win.mono; z: -1; x: 4; y: 4; width: parent.width; height: parent.height; color: "#000000" }

        Row {
            id: row
            x: 16; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 32
            spacing: 14
            Rectangle {
                width: 44; height: 44
                anchors.verticalCenter: parent.verticalCenter
                radius: win.square ? 0 : 22
                color: win.mono ? "#FFFFFF" : "#7C3AED"
                Shape {
                    anchors.centerIn: parent; width: 22; height: 22
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: win.mono ? "#000000" : "#FFFFFF"; strokeWidth: 2; fillColor: "transparent"
                        capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        scale: Qt.size(22 / 24, 22 / 24)
                        PathSvg { path: "M4 10v4h4l5 4V6L8 10z M16 9a4 4 0 0 1 0 6 M19 6a8 8 0 0 1 0 12" }
                    }
                }
            }
            Column {
                width: parent.width - 44 - wave.width - hints.width - 3 * 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text {
                    width: parent.width; elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.Wrap
                    text: Reader.heading
                    color: "#FFFFFF"; font.family: win.t.font; font.pixelSize: 16; font.weight: Font.DemiBold
                }
                Text {
                    visible: text !== ""
                    width: parent.width; elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.Wrap
                    text: Reader.detail
                    color: Qt.rgba(1, 1, 1, 0.76); font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            // The wave: moving while it talks
            Row {
                id: wave
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                height: 32
                Repeater {
                    model: [8, 14, 22, 30, 18, 26, 12, 20, 28, 16, 10, 6]
                    delegate: Rectangle {
                        required property int modelData
                        required property int index
                        width: 3; radius: 1.5
                        anchors.verticalCenter: parent.verticalCenter
                        color: win.mono ? "#FFFFFF" : "#C4B5FD"
                        height: Reader.talking ? modelData : 4
                        Behavior on height { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durFast } }
                        SequentialAnimation on height {
                            running: Reader.talking && win.shown && !Theme.reduceMotion
                            loops: Animation.Infinite
                            NumberAnimation { to: 5 + (index * 11) % 26; duration: 150 + index * 19 }
                            NumberAnimation { to: modelData; duration: 170 + index * 13 }
                        }
                    }
                }
            }
            // Key help
            Column {
                id: hints
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Repeater {
                    model: [{ keys: [Reader.readerKey, "H"], what: qsTr("key help") }, { keys: [qsTr("Ctrl")], what: qsTr("stop talking") }]
                    delegate: Row {
                        required property var modelData
                        spacing: 3
                        Repeater {
                            model: modelData.keys
                            delegate: Rectangle {
                                required property string modelData
                                width: capText.implicitWidth + 10; height: 18
                                radius: win.square ? 0 : 4
                                color: Qt.rgba(1, 1, 1, 0.14)
                                border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.3)
                                Text { id: capText; anchors.centerIn: parent; text: modelData; color: "#FFFFFF"
                                       font.family: win.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                            }
                        }
                        Text { height: 18; verticalAlignment: Text.AlignVCenter; leftPadding: 3; text: modelData.what
                               color: Qt.rgba(1, 1, 1, 0.76); font.family: win.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }
    }
}
