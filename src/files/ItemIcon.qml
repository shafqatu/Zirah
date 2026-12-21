import QtQuick
import QtQuick.Window
import Zirah.Ui

// An item's picture, at any size: a preview of a picture or a PDF's first
// page (image://thumb, made in the background; the kind's drawing shows
// until it's ready), an app's icon, a software package's app with a box
// badge, or the kind's drawing, with a document's type on a coloured tab.
Item {
    id: icon
    property string kind: "doc"
    property string path: ""
    property bool thumb: false
    property real modified: 0
    property string iconSource: ""      // an app's or a package's own picture
    property string appId: ""
    property bool badge: false
    property bool large: false          // the details pane: a bigger shadow
    property string glyph: ""           // a special folder's line drawing (Documents, Pictures…), pressed into its front
    property string cloud: ""           // in a cloud drive: kept, here, online, uploading, fetching, needs (CloudBadge)
    property bool web: false            // it came from the internet: a globe in the same corner
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property real drawScale: Math.min(width / 68, height / 56)
    readonly property bool previewShown: preview.status === Image.Ready
    readonly property string ext: {
        const slash = path.lastIndexOf("/"), dot = path.lastIndexOf(".")
        return dot > slash + 1 ? path.slice(dot + 1).toUpperCase().slice(0, 4) : ""
    }
    readonly property color extColor: {
        const e = ext.toLowerCase()
        if (mono) return t.cText
        if (e === "pdf") return "#DC2626"
        if (["doc", "docx", "odt", "rtf", "pages"].indexOf(e) >= 0) return "#2563EB"
        if (["xls", "xlsx", "ods", "csv", "tsv", "numb"].indexOf(e) >= 0) return "#16A34A"
        if (["ppt", "pptx", "odp", "key"].indexOf(e) >= 0) return "#EA580C"
        if (["zip", "tar", "gz", "tgz", "xz", "zst", "7z", "rar", "bz2"].indexOf(e) >= 0) return "#B45309"
        if (["mp3", "flac", "ogg", "wav", "m4a", "opus"].indexOf(e) >= 0) return "#DB2777"
        if (["mp4", "mkv", "webm", "mov", "avi"].indexOf(e) >= 0) return "#E11D48"
        if (["html", "htm", "css", "js", "ts", "json", "xml", "py", "sh", "c", "cpp", "h", "qml", "rs", "go", "java"].indexOf(e) >= 0) return "#7C3AED"
        if (["iso", "img", "raw", "qcow2"].indexOf(e) >= 0) return "#0891B2"
        return "#64748B"
    }

    // The kind's drawing (and the picture's, until its preview is ready)
    FileIcon {
        anchors.centerIn: parent
        kind: icon.kind === "app" || icon.kind === "pkg" ? "pkg" : icon.kind
        scale: icon.drawScale
        visible: !icon.previewShown && !drawn.visible && !picture.visible && !fallbackTile.visible
        // A document's type, on a tab across its corner
        Rectangle {
            visible: icon.kind === "doc" && icon.ext !== "" && icon.drawScale * 56 >= 30
            x: 11; y: 35
            width: Math.max(20, extLabel.implicitWidth + 7); height: 11
            radius: icon.t.appRadius > 0 ? 2.5 : 0
            color: icon.extColor
            border.width: icon.mono ? 1 : 0
            border.color: icon.t.cBg
            Text {
                id: extLabel
                anchors.centerIn: parent
                text: icon.ext
                color: icon.mono ? icon.t.cBg : "#FFFFFF"
                font.family: icon.t.font; font.pixelSize: 8; font.weight: Font.Bold
                font.letterSpacing: 0.3
            }
        }
    }

    // A special folder's sign on its front, as Home has its house
    PathIcon {
        visible: icon.glyph !== "" && icon.kind === "folder" && icon.drawScale * 56 >= 30
        x: Math.round(icon.width / 2 - size / 2)
        y: Math.round(icon.height / 2 + 7.5 * icon.drawScale - size / 2)
        size: Math.round(17 * icon.drawScale)
        lineWidth: 2.3
        path: icon.glyph
        color: icon.mono ? icon.t.folderStroke : Qt.darker(icon.t.folderC1, icon.t.bevel ? 1.6 : (icon.t.dark ? 1.15 : 1.3))
        opacity: 0.9
    }

    // A picture's or PDF's preview, with a hairline edge and a soft shadow
    Item {
        id: framed
        visible: icon.previewShown
        x: Math.round((icon.width - preview.paintedWidth) / 2)
        y: Math.round((icon.height - preview.paintedHeight) / 2)
        width: Math.round(preview.paintedWidth); height: Math.round(preview.paintedHeight)
        Repeater {
            model: icon.mono || icon.t.hardShadow ? 0 : (icon.large ? 4 : 2)
            delegate: Rectangle {
                required property int index
                x: -index * 0.5; y: 1 + index
                width: framed.width + index; height: framed.height + index * 0.5
                radius: icon.t.appRadius > 0 ? 2 + index : 0
                color: Qt.rgba(0, 0, 0, (icon.t.dark ? 0.22 : 0.07) - index * (icon.t.dark ? 0.04 : 0.012))
            }
        }
        Rectangle {   // classic themes: a hard shadow like their windows
            visible: icon.t.hardShadow === true
            x: 2; y: 2; width: parent.width; height: parent.height
            color: icon.mono ? icon.t.cText : Qt.rgba(0, 0, 0, 0.35)
        }
    }
    Image {
        id: preview
        anchors.fill: parent
        source: icon.thumb && icon.path !== "" ? "image://thumb/" + Math.round(icon.modified) + (icon.mono ? "g" : "") + "/" + encodeURIComponent(icon.path) : ""
        sourceSize: Qt.size(Math.ceil(icon.width * Screen.devicePixelRatio), Math.ceil(icon.height * Screen.devicePixelRatio))
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        smooth: true
        mipmap: true
        cache: true
        opacity: status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
    }
    Rectangle {
        visible: icon.previewShown
        x: framed.x; y: framed.y; width: framed.width; height: framed.height
        color: "transparent"
        border.width: 1
        border.color: icon.mono ? icon.t.cText : (icon.t.dark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.14))
    }

    // Zirah's own apps: their illustrated icon for the theme
    AppIcon {
        id: drawn
        anchors.centerIn: parent
        size: Math.round(Math.min(icon.width, icon.height) * 0.92)
        appId: icon.kind === "app" ? icon.appId : ""
        visible: icon.kind === "app" && illustrated
    }
    IconTile {   // an app whose icon isn't on this computer
        id: fallbackTile
        visible: icon.kind === "app" && !drawn.visible && !picture.visible
        anchors.centerIn: parent
        size: Math.round(Math.min(icon.width, icon.height) * 0.82)
        path: "M4 5h16v14H4z M4 9h16 M7 7h.01 M9.5 7h.01"
        fg: "#475569"; bg: "#E2E8F0"
    }
    Image {
        id: picture
        anchors.centerIn: parent
        width: Math.round(Math.min(icon.width, icon.height) * 0.92); height: width
        source: icon.kind === "app" || icon.kind === "pkg" ? icon.iconSource : ""
        sourceSize: Qt.size(width * 2, height * 2)
        fillMode: Image.PreserveAspectFit
        smooth: true; mipmap: true
        asynchronous: true
        visible: icon.iconSource !== "" && status === Image.Ready && !drawn.visible
    }
    Rectangle {   // a software package: the app's icon with a box badge
        visible: icon.badge && picture.visible
        readonly property real s: Math.max(14, Math.round(picture.width * 0.42))
        x: picture.x + picture.width - s * 0.72; y: picture.y + picture.height - s * 0.72
        width: s; height: s; radius: s / 2
        color: icon.mono ? "#FFFFFF" : icon.t.popSolid
        border.width: icon.mono ? 1.5 : 1
        border.color: icon.mono ? "#000000" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.18)
        PathIcon {
            anchors.centerIn: parent
            size: Math.round(parent.s * 0.62); lineWidth: 2
            path: "M12 3l8 4.5v9L12 21l-8-4.5v-9z M4 7.5l8 4.5l8-4.5 M12 12v9"
            color: icon.mono ? "#000000" : "#B45309"
        }
    }
    // In a cloud drive: where the file is, on its bottom right corner; or
    // that it came from the internet
    CloudBadge {
        state_: icon.cloud !== "" ? icon.cloud : icon.web ? "web" : ""
        size: Math.max(state_ === "web" ? 13 : 10, Math.min(20, Math.round(Math.min(icon.width, icon.height) * 0.27)))
        x: Math.round(icon.width / 2 + Math.min(icon.width, icon.height * 1.2) * 0.32 - size / 2)
        y: Math.round(icon.height - size * 0.95)
    }
}
