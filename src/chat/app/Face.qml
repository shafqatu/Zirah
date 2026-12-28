import QtQuick
import QtQuick.Effects
import Zirah.Ui
import Zirah.Chat

// Someone's face in a chat: the picture they chose, else their first letter on
// the colour the core gives them; a group shows two small heads.
Item {
    id: face
    property string name: ""
    property string picture: ""        // a file the core keeps
    property string tint: ""           // "#rrggbb"
    property bool group: false
    property int size: 38
    width: size; height: size
    readonly property bool round: !Look.square
    Accessible.ignored: true

    Rectangle {
        anchors.fill: parent
        radius: face.round ? width / 2 : 0
        color: Look.faceBg(face.tint)
        border.width: Look.mono ? 1.5 : 0
        border.color: Look.ink
        clip: true
        Image {
            id: pic
            anchors.fill: parent
            visible: face.picture !== "" && status === Image.Ready
            source: face.picture !== "" ? Chat.fileUrl(face.picture) : ""
            sourceSize.width: face.size * 2; sourceSize.height: face.size * 2
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            layer.enabled: face.round && visible
            layer.effect: MultiEffect {
                maskEnabled: true
                maskSource: roundMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
            }
        }
        Rectangle { id: roundMask; anchors.fill: parent; radius: width / 2; visible: false; layer.enabled: true }
        Text {
            anchors.centerIn: parent
            visible: !pic.visible && !face.group
            text: {
                const n = String(face.name || "").trim()
                if (n === "") return "?"
                const cp = n.codePointAt(0)
                return String.fromCodePoint(cp).toUpperCase()
            }
            color: Look.faceInk(face.tint)
            font.family: Theme.t.font; font.pixelSize: Math.round(face.size * 0.42); font.weight: Font.DemiBold
        }
        // Two heads for a group
        Item {
            visible: !pic.visible && face.group
            anchors.centerIn: parent
            width: face.size * 0.62; height: face.size * 0.5
            Repeater {
                model: 2
                Item {
                    x: index === 0 ? 0 : parent.width * 0.42
                    y: index === 0 ? parent.height * 0.08 : 0
                    width: parent.width * 0.58; height: parent.height
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: parent.width * 0.52; height: width; radius: width / 2; color: Look.faceInk(face.tint); opacity: index === 0 ? 0.75 : 1 }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: parent.height * 0.42; radius: Look.square ? 0 : height / 2; color: Look.faceInk(face.tint); opacity: index === 0 ? 0.75 : 1 }
                }
            }
        }
    }
}
