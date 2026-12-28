import QtQuick
import Zirah.Ui
import "Icons.js" as Icons

// A book's cover in the library: its own picture (read by the safe reader),
// or, when it has none, one drawn from its title and author in a colour of
// its own. PDFs carry a small "PDF" mark; a book locked by its shop (DRM)
// shows the lock.
Item {
    id: cv
    property var book: ({})
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: Theme.c.square
    readonly property bool drawn: !book.cover || pic.status === Image.Error
    // A PDF's cover is its first page: the whole page, as tall as the cover,
    // centred on a paper card where its shape differs (never cropped)
    readonly property bool page: book.kind === "pdf" && !drawn

    Rectangle {
        id: shadow
        anchors.fill: parent
        anchors.topMargin: 2; anchors.leftMargin: 2; anchors.rightMargin: -2; anchors.bottomMargin: -3
        radius: cv.square ? 0 : 4
        color: Qt.rgba(0, 0, 0, cv.mono ? 0 : 0.18)
    }
    Rectangle {
        id: face
        anchors.fill: parent
        radius: cv.square ? 0 : 4
        clip: true
        color: cv.mono || cv.page ? "#FFFFFF" : (cv.book.hue || "#334155")
        border.width: cv.mono || cv.t.style === "unix" || cv.t.style === "gray" ? 1 : 0
        border.color: cv.mono ? "#000000" : "#2A2D38"
        Image {
            id: pic
            // A page is as tall as the cover and centred; one much wider than
            // a book (a square or landscape page) fits the cover's width instead
            readonly property real aspect: implicitHeight > 0 ? implicitWidth / implicitHeight : 0.7
            readonly property bool byHeight: aspect * parent.height <= parent.width * 1.12
            anchors.centerIn: parent
            width: cv.page ? height * aspect : parent.width
            height: !cv.page || byHeight ? parent.height : parent.width / aspect
            visible: !cv.drawn
            source: cv.book.cover || ""
            fillMode: cv.page ? Image.Stretch : Image.PreserveAspectCrop
            asynchronous: true
            smooth: true
            sourceSize: Qt.size(240, 360)
        }
        // Drawn: a light from the top, the author in capitals, the title, an ornament
        Rectangle {
            visible: cv.drawn && !cv.mono
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0.18) }
                GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.22) }
            }
        }
        Rectangle {
            visible: cv.drawn
            x: 0; width: 4; height: parent.height
            color: Qt.rgba(0, 0, 0, cv.mono ? 0 : 0.18)
        }
        Column {
            visible: cv.drawn
            x: parent.width * 0.1; y: parent.height * 0.08
            width: parent.width * 0.8
            spacing: parent.height * 0.03
            Text {
                width: parent.width
                text: (cv.book.author || "").toUpperCase()
                elide: Text.ElideRight
                color: cv.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.85)
                font.family: cv.t.font; font.pixelSize: Math.round(Math.max(6, cv.width * 0.055)); font.letterSpacing: 1
            }
            Text {
                width: parent.width
                text: cv.book.title || ""
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
                lineHeight: 0.95
                color: cv.mono ? "#000000" : "#FFFFFF"
                font.family: "P052"; font.pixelSize: Math.round(Math.max(8, cv.width * 0.11))
            }
        }
        Item {
            visible: cv.drawn
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height * 0.7
            width: parent.width * 0.3; height: width
            Rectangle { anchors.fill: parent; radius: width / 2; color: "transparent"; border.width: Math.max(1, width * 0.06); border.color: cv.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.8) }
            Rectangle { anchors.centerIn: parent; width: Math.max(1, parent.width * 0.06); height: parent.height * 1.3; color: cv.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.8) }
        }
    }
    // The paper's edge, so a white page shows on a white library
    Rectangle {
        visible: cv.page
        anchors.fill: parent
        radius: face.radius
        color: "transparent"
        border.width: 1
        border.color: cv.mono ? "#000000" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, cv.t.dark ? 0.5 : 0.16)
    }
    // PDF
    Rectangle {
        visible: cv.book.kind === "pdf"
        anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 4
        width: pdfText.implicitWidth + 8; height: 14
        radius: cv.square ? 0 : 3
        color: cv.mono ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.92)
        border.width: cv.mono ? 1 : 0; border.color: "#000000"
        Text { id: pdfText; anchors.centerIn: parent; text: "PDF"; color: cv.mono ? "#000000" : Qt.darker(cv.book.hue || "#334155", 1.3); font.family: cv.t.font; font.pixelSize: 8; font.weight: Font.Bold }
    }
    // Locked by its shop
    Rectangle {
        visible: cv.book.locked === true
        anchors.fill: parent
        radius: face.radius
        color: Qt.rgba(0, 0, 0, cv.mono ? 0.5 : 0.35)
        Rectangle {
            anchors.centerIn: parent
            width: Math.min(40, parent.width * 0.42); height: width; radius: width / 2
            color: cv.mono ? "#FFFFFF" : "#F59E0B"
            border.width: cv.mono ? 1.5 : 0; border.color: "#000000"
            PathIcon { lineWidth: Icons.stroke(size); anchors.centerIn: parent; size: parent.width * 0.55; path: Icons.lock; color: cv.mono ? "#000000" : "#FFFFFF" }
        }
    }
}
