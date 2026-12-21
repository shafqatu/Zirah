import QtQuick
import Zirah.Ui
import Zirah.Calendar

// A person's round monogram (or a contact's picture when there is one)
Rectangle {
    id: face
    property string name: ""
    property string key: name
    property string photo: ""          // a card's uid: its picture from Contacts
    property int size: 22
    property color ring: "transparent"
    property string status: ""         // ACCEPTED, DECLINED, TENTATIVE, NEEDS-ACTION: a small mark
    width: size; height: size
    radius: Look.square ? 0 : size / 2
    color: Look.faceOf(key)
    border.width: ring === "transparent" ? 0 : 2
    border.color: ring
    Text {
        anchors.centerIn: parent
        visible: pic.status !== Image.Ready
        text: Look.initials(face.name)
        color: "#FFFFFF"
        font.family: Theme.t.font; font.pixelSize: Math.max(8, Math.round(face.size * 0.4)); font.weight: Font.Bold
    }
    Image {
        id: pic
        anchors.fill: parent; anchors.margins: face.border.width
        visible: status === Image.Ready && !Look.mono
        source: face.photo ? "image://pim/" + face.photo : ""
        sourceSize: Qt.size(face.size * 2, face.size * 2)
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
    }
    Rectangle {
        visible: face.status === "ACCEPTED" || face.status === "DECLINED" || face.status === "TENTATIVE"
        width: Math.max(9, face.size * 0.42); height: width; radius: Look.square ? 0 : width / 2
        anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: -2
        color: Look.mono ? "#FFFFFF" : (face.status === "ACCEPTED" ? "#16A34A" : face.status === "DECLINED" ? "#DC2626" : "#D97706")
        border.width: Look.mono ? 1 : 1.5
        border.color: Look.mono ? "#000000" : Look.paper
        PathIcon {
            anchors.centerIn: parent
            size: parent.width - 3; lineWidth: 3.4
            path: face.status === "ACCEPTED" ? Look.icons.check : face.status === "DECLINED" ? Look.icons.close : "M8 12h8"
            color: Look.mono ? "#000000" : "#FFFFFF"
        }
    }
    Accessible.role: Accessible.StaticText
    Accessible.name: name
}
