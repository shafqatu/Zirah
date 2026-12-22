import QtQuick
import Zirah.Ui
import Zirah.Widgets

// Photo frame: a picture from your Pictures folder (not screenshots), a new
// one every 10 minutes, with its folder's name ("Hunza, last summer")
Widget {
    id: w
    title: qsTr("Photo frame")
    size: Widget.Photo
    bare: true
    reads: ["photos"]
    onClicked: ZirahFeeds.open("zirah/photo")

    readonly property var p: ZirahFeeds.photo

    // A row of its right-click menu (ownwidgets.json "menu"), from the host's ZirahPlacement.qml
    function menuPicked(name) {
        if (name === "next") ZirahFeeds.nextPhoto()
    }

    Item {
        width: w.width
        height: w.height
        LayoutMirroring.enabled: Look.rtl
        LayoutMirroring.childrenInherit: true

        Image {
            id: picture
            anchors.fill: parent
            visible: w.p.has === true
            source: w.p.has ? w.p.url : ""
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            autoTransform: true
            cache: false
            sourceSize.width: w.width * 2
            sourceSize.height: w.height * 2
            opacity: status === Image.Ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 300 } }
        }

        Rectangle {
            visible: w.p.has === true && caption.text !== ""
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 10
            width: Math.min(caption.implicitWidth + 16, parent.width - 24)
            height: caption.implicitHeight + 4
            radius: Look.square ? 0 : 6
            color: Look.mono ? "#FFFFFF" : Qt.rgba(0, 0, 0, 0.45)
            border.width: Look.mono ? 1 : 0
            border.color: "#000000"
            Label {
                id: caption
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.parent.width - 40)
                small: true
                bold: true
                elide: Text.ElideRight
                color: Look.mono ? "#000000" : "#FFFFFF"
                text: w.p.caption || ""
            }
        }

        // No pictures in Pictures
        Column {
            visible: w.p.has === false
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 16
            spacing: 6
            PathIcon {
                anchors.left: parent.left
                path: "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15.5 9.5h.01"
                size: 28
                color: Look.muted
            }
            Label { width: parent.width; bold: true; wrapMode: Text.Wrap; text: qsTr("No pictures yet") }
            Label { width: parent.width; small: true; muted: true; wrapMode: Text.Wrap; text: qsTr("Pictures in your Pictures folder take turns here.") }
        }
    }
}
