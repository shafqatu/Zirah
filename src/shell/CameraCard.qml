import QtQuick
import Zirah.Ui
import Zirah.Shell

// The camera's cards (CameraGuard, cameraguard.h), drawn with the security
// questions in SecurityPrompts.qml as on the canvas board "Camera for other
// apps": top right, never taking the keyboard.
//   camera  "Firefox wants to use the camera" / "A program wants to use the
//           camera": who, where it came from, Next time (Ask every time /
//           Always allow), a countdown, Don't allow / Allow
//   wifi    "Join “Cafe Example”?": security, Treat it as (A public network /
//           Home or work), Not now / Join
Rectangle {
    id: card
    property var item: ({})
    readonly property var t: Theme.t
    readonly property bool wifi: item.kind === "wifi"
    readonly property bool square: t.popRadius === 0
    readonly property bool mono: t.style === "mono"
    readonly property color camGreen: mono ? "#000000" : ({ Glass: "#4ADE80", Gel: "#1E9E48", "Unix Classic": "#3F6E4C", "Gray Classic": "#008000" })[Theme.name] || "#16A34A"
    property bool always: item.always === true
    property bool home: false
    property real now: Date.now() / 1000
    readonly property real secondsLeft: Math.max(0, (item.wait || 18) - (now - (item.since || now)))

    radius: t.popRadius
    color: t.popSolid
    border.width: 1
    border.color: t.popBorder
    height: body.implicitHeight + 28
    Accessible.role: Accessible.AlertMessage
    Accessible.name: title.text
    Timer { interval: 500; repeat: true; running: !card.wifi; onTriggered: card.now = Date.now() / 1000 }

    Column {
        id: body
        x: 14; y: 14
        width: parent.width - 28
        spacing: 10

        Row {
            spacing: 10
            width: parent.width
            Rectangle {
                width: 34; height: 34
                radius: card.square ? 0 : 9
                color: card.mono ? "#FFFFFF" : Qt.rgba(Qt.color(card.camGreen).r, Qt.color(card.camGreen).g, Qt.color(card.camGreen).b, 0.14)
                border.width: card.mono ? 1 : 0; border.color: "#000000"
                PathIcon {
                    anchors.centerIn: parent; size: 18; lineWidth: 2
                    path: card.wifi ? "M2.5 9a14 14 0 0 1 19 0 M5.5 12.5a9.5 9.5 0 0 1 13 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h0.01"
                                    : "M3 7a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z M16 10l5-3v10l-5-3"
                    color: card.camGreen
                }
            }
            Column {
                width: parent.width - 44
                Text {
                    id: title
                    width: parent.width; wrapMode: Text.Wrap
                    text: card.wifi ? qsTr("Join “%1”?").arg(card.item.ssid)
                          : card.item.firefox ? qsTr("Firefox wants to use the camera")
                          : card.item.own ? qsTr("%1 wants to use the camera").arg(card.item.app)
                          : qsTr("A program wants to use the camera")
                    color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: card.wifi ? qsTr("Zirah Camera read a Wi-Fi code just now")
                          : card.item.strict ? qsTr("Strict: every camera use asks, Zirah's own too")
                          : card.item.firefox ? qsTr("The first time since you installed Zirah")
                          : qsTr("It asked PipeWire for the camera, not through Zirah")
                    color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }

        // What and who
        Rectangle {
            width: parent.width; height: rows.implicitHeight + 14
            radius: card.square ? 0 : 8
            color: Theme.c.card
            border.width: 1; border.color: Theme.c.cardBorder
            Column {
                id: rows
                x: 10; y: 7; width: parent.width - 20
                spacing: 4
                Repeater {
                    model: card.wifi
                           ? [[qsTr("Security"), card.item.security], [qsTr("If unsure"), qsTr("A code on a wall can be anyone's. Join only a network you expect here.")]]
                           : card.item.firefox
                             ? [[qsTr("Program"), qsTr("Firefox ESR · came with Zirah")], [qsTr("Websites"), qsTr("Firefox asks for each site itself. This answer is for Firefox as a whole.")],
                                [qsTr("While on"), qsTr("The top bar's green light names Firefox")]]
                             : [[qsTr("Program"), card.item.program], [qsTr("Started from"), card.item.parent || qsTr("not known")],
                                [qsTr("Camera"), card.item.camera || qsTr("The camera")], [qsTr("Meanwhile"), qsTr("It waits until you answer")]]
                    delegate: Row {
                        required property var modelData
                        spacing: 8
                        Text { width: 76; text: modelData[0]; color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11) }
                        Text { width: rows.width - 84; wrapMode: Text.Wrap; text: modelData[1]; color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }

        // Next time / Treat it as
        Row {
            spacing: 8
            visible: !(card.item.strict === true)
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: card.wifi ? qsTr("Treat it as") : qsTr("Next time")
                color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
            }
            Segmented {
                options: card.wifi ? [{ label: qsTr("A public network"), value: false }, { label: qsTr("Home or work"), value: true }]
                                   : [{ label: qsTr("Ask every time"), value: false }, { label: qsTr("Always allow"), value: true }]
                current: card.wifi ? card.home : card.always
                fontSize: 11
                onPicked: (v) => { if (card.wifi) card.home = v; else card.always = v }
            }
        }

        // Answers
        Item {
            width: parent.width; height: 30
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - buttons.width - 8
                elide: Text.ElideRight
                text: card.wifi ? qsTr("Nothing is sent until you choose")
                      : qsTr("%1 s left, then: not this time").arg(Math.ceil(card.secondsLeft))
                color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5)
            }
            Row {
                id: buttons
                anchors.right: parent.right
                spacing: 8
                FButton {
                    text: card.wifi ? qsTr("Not now") : qsTr("Don't allow")
                    onClicked: card.wifi ? CameraGuard.answerWifi(card.item.id, false, false) : CameraGuard.answer(card.item.id, false, false)
                }
                FButton {
                    primary: true
                    text: card.wifi ? qsTr("Join") : qsTr("Allow")
                    onClicked: card.wifi ? CameraGuard.answerWifi(card.item.id, true, card.home) : CameraGuard.answer(card.item.id, true, card.always)
                }
            }
        }
        // The countdown
        Rectangle {
            visible: !card.wifi
            width: parent.width; height: 3; radius: 1.5
            color: Theme.c.divider
            Rectangle { width: parent.width * card.secondsLeft / (card.item.wait || 18); height: 3; radius: 1.5; color: card.t.accent }
        }
    }
}
