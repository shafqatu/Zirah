import QtQuick
import Zirah.Ui

// A found file's small picture in the search box: its thumbnail (the sealed
// reader's), a folder, or a badge in the kind's colour with its type (PDF,
// XLSX, MD…). Mono draws every badge in black and white.
Item {
    id: badge
    property string name: ""
    property string filter: ""      // pdf, sheet, document, slides, picture, music, video, text, code, ebook, folder, archive, app
    property string thumb: ""
    property int size: 28
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property string ext: {
        const dot = name.lastIndexOf(".")
        return dot > 0 ? name.slice(dot + 1).toUpperCase().slice(0, 4) : ""
    }
    readonly property color hue: ({ pdf: "#DC2626", sheet: "#16A34A", document: "#2563EB", slides: "#EA580C", picture: "#0891B2",
                                    music: "#9333EA", video: "#DB2777", ebook: "#B45309", code: "#475569", text: "#64748B",
                                    archive: "#78716C", app: "#4F46E5" })[filter] || "#64748B"
    width: size; height: size

    FileIcon {
        visible: badge.filter === "folder"
        anchors.centerIn: parent
        kind: "folder"
        scale: badge.size / 68
    }
    Rectangle {
        visible: badge.filter !== "folder" && thumbImage.status !== Image.Ready
        anchors.centerIn: parent
        width: badge.size * 0.78; height: badge.size
        radius: badge.t.popRadius > 0 ? 3 : 0
        color: badge.mono ? "#FFFFFF" : Qt.tint("#FFFFFF", Qt.alpha(badge.hue, 0.1))
        border.width: badge.mono ? 1.5 : 1
        border.color: badge.mono ? "#000000" : Qt.alpha(badge.hue, 0.45)
        Rectangle {
            anchors.bottom: parent.bottom; anchors.bottomMargin: badge.size * 0.14
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width + 6, label.implicitWidth + 6); height: badge.size * 0.36
            radius: badge.t.popRadius > 0 ? 2 : 0
            color: badge.mono ? "#000000" : badge.hue
            Text {
                id: label
                anchors.centerIn: parent
                text: badge.ext
                color: "#FFFFFF"
                font.family: badge.t.font; font.pixelSize: Math.max(7, badge.size * 0.24); font.weight: Font.Bold
            }
        }
    }
    Image {
        id: thumbImage
        anchors.fill: parent
        visible: status === Image.Ready && badge.filter !== "folder"
        source: badge.thumb ? "file://" + badge.thumb : ""
        sourceSize: Qt.size(badge.size * 2, badge.size * 2)
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        layer.enabled: badge.mono
    }
}
