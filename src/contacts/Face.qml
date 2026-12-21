import QtQuick
import Zirah.Ui
import Zirah.Contacts

// A person's face: their picture (from zirah-pim, image://pim/<uid>, cut to
// a circle and in the theme's look by the picture provider itself, so it
// needs no shaders), or their initials on their colour. Round, square in the
// square themes; one bit in Mono, muted in Unix Classic.
Item {
    id: face
    property string uid: ""
    property bool hasPhoto: false
    property string initials: "?"
    property color tint: "#64748B"
    property int size: 28
    property int version: 0              // changes when a picture was changed
    property bool ring: false
    width: size; height: size
    readonly property bool pictured: hasPhoto && uid !== "" && pic.status === Image.Ready
    readonly property string looks: (Look.square ? "" : "&round") + (Look.mono ? "&mono" : (Look.unix ? "&muted" : ""))

    Rectangle {
        anchors.fill: parent
        visible: !face.pictured
        radius: Look.square ? 0 : width / 2
        color: Look.faceBg(face.tint)
        border.width: Look.mono || Look.classic || face.ring ? 1 : 0
        border.color: face.ring ? "#FFFFFF" : (Look.mono ? Look.ink : Look.cardBorder)
        Text {
            anchors.centerIn: parent
            text: face.initials || "?"
            color: Look.mono ? Look.paper : "#FFFFFF"
            font.family: Theme.t.font; font.pixelSize: Math.max(9, Math.round(face.size * 0.36)); font.weight: Font.Bold
        }
    }
    Image {
        id: pic
        anchors.fill: parent
        visible: face.pictured
        asynchronous: true
        cache: false
        smooth: true
        fillMode: Image.PreserveAspectCrop
        sourceSize: Qt.size(Math.min(512, face.size * 2), Math.min(512, face.size * 2))
        source: face.hasPhoto && face.uid ? "image://pim/" + face.uid + "?" + face.version + face.looks : ""
    }
    Rectangle {
        anchors.fill: parent
        visible: face.pictured && (Look.mono || Look.classic || face.ring)
        radius: Look.square ? 0 : width / 2
        color: "transparent"
        border.width: face.ring ? 3 : 1
        border.color: face.ring ? "#FFFFFF" : (Look.mono ? Look.ink : Look.cardBorder)
    }
}
