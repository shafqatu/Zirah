import QtQuick
import QtQuick.Effects
import Zirah.Ui
import Zirah.ControlPanel

// About this picture (Control Panel › Wallpaper): a painting's, a photograph's
// or NASA's picture whole, as its owner shows it (the wallpaper is cropped to
// the screen), who made it and when, where, whose it is, and its licence. The
// picture's entry in index.json says all of it (and, for one fetched from the
// More pictures shelf, "dir": where its whole picture is).
NetSheet {
    id: sheet
    property var page                    // WallpaperPage: its words, and choose()
    property var pic: ({})
    property string value: ""            // the picture's id in the theme on show (unix-…, mono-…)
    readonly property bool nasa: pic.owner === "NASA"
    readonly property bool photo: (pic.photographer || "") !== ""
    readonly property bool unsplash: (pic.url || "").startsWith("https://unsplash.com/")
    readonly property string style: Theme.t.style
    readonly property bool toned: style === "unix" || style === "gray" || style === "mono"
    cardWidth: 640
    Accessible.name: title.text
    function show(p, v) { pic = p; value = v; open = true }

    function when(p) {
        if (!p) return ""
        if (p.day) return Say.date(new Date(p.day + "T12:00:00"), "d MMMM yyyy")
        if (!p.year) return ""
        return p.circa ? qsTr("about %1").arg(Say.digits(p.year)) : Say.digits(p.year)
    }

    component Words: Text {
        textFormat: Text.PlainText
        color: sheet.t.text
        font.family: sheet.t.font; font.pixelSize: Theme.fs(13)
        wrapMode: Text.Wrap
    }
    // One fact: what it is on the left, the fact on the right
    component Fact: Row {
        id: fact
        property string label
        property string text
        width: parent ? parent.width : 0
        spacing: 12
        visible: text !== ""
        Words { width: 120; text: fact.label; color: sheet.t.muted; font.pixelSize: Theme.fs(12) }
        Words { width: fact.width - 132; text: fact.text; font.pixelSize: Theme.fs(12.5) }
    }

    Column {
        width: parent.width
        spacing: 3
        Words {
            id: title
            width: parent.width
            text: sheet.page ? sheet.page.say(sheet.pic.name || "") : ""
            font.pixelSize: Theme.fs(18); font.weight: Font.Bold
            Accessible.role: Accessible.Heading; Accessible.name: text
        }
        Words {
            width: parent.width
            color: sheet.t.muted
            text: {
                const who = sheet.pic.maker || sheet.pic.photographer || (sheet.pic.place && sheet.page ? sheet.page.say(sheet.pic.place) : "") || (sheet.pic.mission ? "NASA, " + sheet.pic.mission : "")
                const w = sheet.when(sheet.pic)
                return who !== "" && w !== "" ? qsTr("%1, %2").arg(who).arg(w) : who + w
            }
        }
    }

    // The whole work
    Rectangle {
        id: frame
        width: parent.width
        readonly property int turned: sheet.pic.turned || 0
        readonly property bool sideways: turned === 90 || turned === 270
        // width ÷ height as it's shown (turned back upright where the file lies on its side)
        readonly property real ratio: whole.implicitWidth > 0 && whole.implicitHeight > 0
                                      ? (sideways ? whole.implicitHeight / whole.implicitWidth : whole.implicitWidth / whole.implicitHeight) : 1.5
        height: Math.min(360, width / ratio) + 16
        radius: sheet.c.square ? 0 : 10
        color: sheet.c.mono ? sheet.c.bg : sheet.t.dark ? Qt.rgba(0, 0, 0, 0.25) : Qt.rgba(0, 0, 0, 0.05)
        border.width: sheet.c.mono ? 1 : 0; border.color: sheet.t.text
        readonly property real shownH: height - 16
        readonly property real shownW: Math.min(width - 16, shownH * ratio)
        Image {
            id: whole
            anchors.centerIn: parent
            width: frame.sideways ? frame.shownH : frame.shownW
            height: frame.sideways ? frame.shownW : frame.shownH
            rotation: frame.turned
            source: sheet.pic.whole ? "file://" + (sheet.pic.dir || "/usr/share/zirah/wallpapers") + "/" + sheet.pic.whole + ".webp" : ""
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            smooth: true; mipmap: true
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("%1, the whole work").arg(title.text)
            // In the classic themes the picture keeps to the theme's colours, as the wallpaper does
            layer.enabled: sheet.toned && GraphicsInfo.api !== GraphicsInfo.Software
            layer.effect: MultiEffect {
                saturation: sheet.style === "mono" ? -1 : -0.45
                contrast: sheet.style === "mono" ? 0.35 : 0
            }
        }
    }
    Words {
        width: parent.width
        color: sheet.t.muted; font.pixelSize: Theme.fs(12)
        text: sheet.nasa || sheet.photo ? qsTr("The whole photograph. Your wallpaper shows part of it, cropped to fit the screen.")
                         : qsTr("The whole work. Your wallpaper shows part of it, cropped to fit the screen.")
    }

    // What it is, and whose
    Column {
        width: parent.width
        spacing: 8
        Fact { label: qsTr("Title"); text: sheet.pic.title && sheet.pic.title !== sheet.pic.name ? sheet.pic.title : "" }
        Fact { label: qsTr("Made by"); text: sheet.pic.maker || "" }
        Fact { label: qsTr("Photograph by"); text: sheet.pic.photographer || "" }
        Fact { label: sheet.photo ? qsTr("Place") : qsTr("Made in"); text: sheet.pic.place && sheet.page ? sheet.page.say(sheet.pic.place) : "" }
        Fact { label: qsTr("Mission"); text: sheet.pic.mission || "" }
        Fact { label: sheet.nasa ? qsTr("Taken") : qsTr("Date"); text: sheet.when(sheet.pic) }
        Fact { label: sheet.nasa ? qsTr("Photograph") : qsTr("Owned by")
               text: !sheet.pic.owner ? "" : sheet.pic.number ? qsTr("%1, no. %2").arg(sheet.pic.owner).arg(sheet.pic.number) : sheet.pic.owner }
        Fact {
            label: qsTr("Licence")
            text: sheet.pic.licence === "cc0" ? qsTr("Public domain (CC0): the museum gives this picture to everyone, to use as they like.")
                : sheet.pic.licence === "public-domain" ? qsTr("Public domain: NASA’s photographs are free for everyone to use.")
                : sheet.pic.licence === "unsplash" ? (sheet.pic.owner ? qsTr("The Unsplash Licence: the museum shared it on Unsplash, free for everyone to use.")
                                                                      : qsTr("The Unsplash Licence: its maker shared it on Unsplash, free for everyone to use.")) : ""
        }
        Fact { label: qsTr("Copy from"); text: sheet.pic.copy ? qsTr("Wikimedia Commons, as the museum published it") : "" }
    }

    Item {
        width: parent.width
        height: 34
        DialogButton {
            anchors.left: parent.left
            text: sheet.unsplash ? qsTr("Open its page on Unsplash") : sheet.nasa ? qsTr("Open NASA’s page") : qsTr("Open the museum’s page")
            visible: (sheet.pic.url || "") !== ""
            onClicked: Qt.openUrlExternally(sheet.pic.url)
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            DialogButton { text: qsTr("Close"); onClicked: sheet.close() }
            DialogButton {
                visible: sheet.page && sheet.page.chosen !== sheet.value
                primary: true
                text: qsTr("Use as wallpaper")
                onClicked: { sheet.page.choose(sheet.value); sheet.close() }
            }
        }
    }
}
