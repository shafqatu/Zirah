import QtQuick
import QtQuick.Window
import QtQuick.Effects

// An app's icon for the current theme. Zirah's own apps show their
// illustrated drawing (FxIcon, branding/icons: one drawing, painted the way
// each theme paints), so the dock and launcher look designed in every theme.
// Other apps keep their own icon on a tinted tile; Mono shows it in black and
// white and Unix Classic in muted colours, so it doesn't shout over the rest.
// Web apps (org.zirah.Site.*, Control Panel › Web Apps) show the site's own
// icon whole and exactly as the site made it, in every theme; one with no icon
// of its own has a Zirah letter tile (letter.svg), which is toned like ours.
Item {
    id: tile
    property string appId: ""
    property string icon: ""
    property int size: 48
    // The largest size it will be drawn at (the dock's tiles grow under the
    // pointer): pictures are decoded once at that size, not at every step
    property int maxSize: size
    property int radius: Theme.t.tileRadius
    // An app from a Linux box (Lockers): the box's letter and colour in the corner
    property string badge: ""
    property color badgeColor: "#64748B"
    readonly property var t: Theme.t
    width: size; height: size

    // Zirah's apps and their drawings (desktop id → FxIcon id)
    readonly property var drawings: ({
        "org.zirah.Files": "files", "org.zirah.Notes": "notes", "org.zirah.Terminal": "terminal",
        "org.zirah.ControlPanel": "controlpanel", "org.zirah.TaskManager": "taskmanager", "org.zirah.Console": "console",
        "org.zirah.DiskUsage": "diskusage", "org.zirah.Calculator": "calculator", "org.zirah.Mail": "mail",
        "org.zirah.Passwords": "passwords", "org.zirah.Reader": "reader", "org.zirah.PDF": "reader", "org.zirah.Scan": "scan", "org.zirah.Installer": "installer",
        "org.zirah.NetworkMonitor": "netmonitor", "org.zirah.Downloads": "downloadmanager", "org.zirah.Screenshot": "screenshot", "org.zirah.Whiteboard": "whiteboard", "org.zirah.Paint": "paint", "org.zirah.Lockers": "containers", "org.zirah.Pictures": "imageviewer", "org.zirah.Video": "videoplayer", "org.zirah.Audio": "audioplayer", "org.zirah.Recorder": "recorder", "org.zirah.Camera": "camera", "org.zirah.Nearby": "nearby", "org.zirah.Store": "store", "org.zirah.Jobs": "jobs", "org.zirah.Workflows": "workflows", "org.zirah.Calendar": "calendar", "org.zirah.Office": "office", "org.zirah.Contacts": "contacts", "org.zirah.Ask": "ai", "org.zirah.Phone": "phone", "org.zirah.Clocks": "clocks", "org.zirah.Weather": "weather", "org.zirah.Chat": "chat", "org.zirah.Dictionary": "dictionary", "org.zirah.Help": "help", "org.zirah.Problems": "help", "org.zirah.Once": "once", "org.zirah.VirusCheck": "viruscheck", "org.zirah.Friend": "friend", "org.zirah.Travel": "travel", "org.zirah.Ludo": "ludo", "org.zirah.FilePicker": "files", "user-trash": "trash", "user-trash-full": "trash", "trash": "trash"
    })
    readonly property string drawing: drawings[appId.replace(/\.desktop$/, "")] || drawings[icon] || ""
    // True when the illustrated drawing shows (a Zirah app, and the picture is installed)
    readonly property bool illustrated: fx.available || professor || doctor
    // Ask Professor: his own face (branding/professor), in pen and ink in Mono
    readonly property bool professor: appId.replace(/\.desktop$/, "") === "org.zirah.Ask" && face.status === Image.Ready
    // Zirah Doctor: the professor as a doctor on a teal tile (DoctorIcon)
    readonly property bool doctor: appId.replace(/\.desktop$/, "") === "org.zirah.Doctor" && doctorIcon.available
    readonly property bool site: appId.replace(/\.desktop$/, "").startsWith("org.zirah.Site.")
    readonly property bool siteLetter: site && icon.endsWith("/letter.svg")

    Image {
        id: face
        anchors.fill: parent
        source: tile.appId.startsWith("org.zirah.Ask") ? "file:///usr/share/zirah/professor/face-" + (tile.t.style === "mono" ? "pen" : "ink") + ".webp" : ""
        sourceSize: Qt.size(Math.max(tile.size, tile.maxSize) * Screen.devicePixelRatio, Math.max(tile.size, tile.maxSize) * Screen.devicePixelRatio)
        smooth: true; mipmap: true
    }
    DoctorIcon {
        id: doctorIcon
        visible: tile.doctor
        // (read only for Zirah Doctor: other apps don't even look for his picture)
        wanted: tile.appId.startsWith("org.zirah.Doctor")
        size: tile.size
        maxSize: tile.maxSize
    }
    FxIcon {
        id: fx
        visible: !tile.professor && !tile.doctor && available
        anchors.fill: parent
        size: tile.size
        maxSize: tile.maxSize
        iconId: tile.drawing
    }

    // Everything else: the app's own icon on a tile tinted from its id
    readonly property var palette: ["#DBEAFE", "#E0E7FF", "#FCE7F3", "#FEE2E2", "#FFEDD5", "#DCFCE7", "#CCFBF1", "#E2E8F0", "#FEF3C7", "#EDE9FE"]
    function tint(id) {
        let h = 0
        for (let i = 0; i < id.length; i++) h = (h * 31 + id.charCodeAt(i)) & 0x7fffffff
        return palette[h % palette.length]
    }
    Item {
        anchors.fill: parent
        visible: !fx.available && !tile.professor && !tile.doctor
        Rectangle {
            visible: !tile.site
            anchors.fill: parent
            radius: tile.radius
            color: tile.t.iconMono ? "#FFFFFF" : (tile.t.dark ? Qt.rgba(1, 1, 1, 0.14) : tile.tint(tile.appId))
            border.width: 1
            border.color: tile.t.tileBorder
            Rectangle {   // gel gloss
                visible: tile.t.tileGloss === true
                anchors.fill: parent; anchors.margins: 1; radius: Math.max(0, tile.radius - 1)
                gradient: Gradient { GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0.8) } GradientStop { position: 0.49; color: Qt.rgba(1, 1, 1, 0.2) } GradientStop { position: 0.51; color: Qt.rgba(1, 1, 1, 0) } GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0) } }
            }
            Item {   // bevel for the classic themes
                visible: tile.t.bevel === true
                anchors.fill: parent; anchors.margins: 1
                Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top } height: 1; color: tile.t.bevelLight }
                Rectangle { anchors { left: parent.left; top: parent.top; bottom: parent.bottom } width: 1; color: tile.t.bevelLight }
                Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: tile.t.bevelDark }
                Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: tile.t.bevelDark }
            }
        }
        Image {
            id: picture
            anchors.centerIn: parent
            width: tile.site ? tile.size : Math.round(tile.size * 0.62); height: width
            source: tile.icon !== "" && !tile.doctor ? "image://themeicon/" + tile.icon : ""   // every Zirah program registers this provider
            // Sharp at 300% too, at the largest size it's drawn
            sourceSize: {
                const most = Math.max(tile.size, tile.maxSize)
                const px = (tile.site ? most : Math.round(most * 0.62)) * Math.max(2, Screen.devicePixelRatio)
                return Qt.size(px, px)
            }
            smooth: true
            asynchronous: true
            readonly property bool toned: (tile.t.style === "mono" || tile.t.style === "unix") && (!tile.site || tile.siteLetter)
            // Drawn without a graphics chip, effects leave nothing at all: its own colours then
            layer.enabled: toned && GraphicsInfo.api !== GraphicsInfo.Software
            layer.effect: MultiEffect {
                saturation: tile.t.style === "mono" ? -1 : -0.45
                contrast: tile.t.style === "mono" ? 0.55 : 0
            }
        }
    }

    Rectangle {
        visible: tile.badge !== ""
        z: 5
        width: Math.max(12, Math.round(tile.size * 0.36)); height: width
        x: tile.size - width * 0.8; y: tile.size - width * 0.8
        radius: tile.t.appRadius === 0 ? 0 : Math.round(width * 0.28)
        color: tile.t.style === "mono" ? "#000000" : tile.badgeColor
        border.width: Math.max(1.5, tile.size / 32)
        border.color: tile.t.style === "mono" ? "#FFFFFF" : (tile.t.dark ? "#26262A" : "#FFFFFF")
        Text {
            anchors.centerIn: parent
            text: tile.badge
            color: "#FFFFFF"
            font.family: tile.t.font; font.weight: Font.Black; font.pixelSize: Math.round(parent.width * 0.58)
        }
    }
}
