import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Terminal
import "Looks.js" as Looks

// Terminal's Looks › Background, in the Looks sheet and in Settings › Looks:
// what's behind the text. Five tiles, each a small live picture of the page
// (Plain, See-through, Wallpaper, Picture, Gradient); for a picture its file
// and Choose… (with none chosen, Terminal's own hills by the page's colours:
// Looks.hills()); for the wallpaper or a picture, Fade and Soften, how it fits,
// and how easy the text is to read across the page (Main measures it:
// `readability`). TerminalApp.background "" is see-through, or plain on the
// Basic effects, where nothing behind a window can show.
// The width comes from outside; implicitHeight is the content's.
Item {
    id: pane
    property var look: null               // what the page wears now (Main's look): bg, fg, palette, alpha
    property var readability: null        // { minContrast, before, curve: [40] } from Main, or null
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool square: t.appRadius === 0
    readonly property bool mono: t.style === "mono"
    readonly property bool basic: Theme.level === "Basic"
    // What's behind the text now
    readonly property string mode: {
        const b = TerminalApp.background
        if (b === "" || (b === "see-through" && basic)) return basic ? "plain" : "see-through"
        return b
    }
    readonly property bool pictured: mode === "wallpaper" || mode === "picture"
    // The picture: the person's, or Terminal's own hills (dusk, day, or in outline
    // in Mono), as Main picks them
    readonly property bool ownPicture: TerminalApp.picture !== ""
    readonly property string picture: ownPicture ? TerminalApp.picture
        : Looks.hills(look ? look.bg : "#0F172A", Theme.name === "Mono" && !(look && look.scheme))
    readonly property color pageBg: look ? (mono ? "#000000" : look.bg) : "#0F172A"
    readonly property color pageFg: look ? (mono ? "#FFFFFF" : look.fg) : "#E2E8F0"
    readonly property color pageGreen: look && look.palette && !mono ? look.palette[2] : pageFg
    readonly property real pageAlpha: look && look.alpha !== undefined ? look.alpha : 0.92
    readonly property color accSoft: mono ? "transparent" : alpha(c.accent, t.dark ? 0.16 : 0.1)
    readonly property int labelW: Math.min(104, Math.round(width * 0.3))
    property string waiting: ""
    implicitWidth: 376
    implicitHeight: col.implicitHeight
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Background")

    function alpha(col, a) { const q = Qt.color(String(col)); return Qt.rgba(q.r, q.g, q.b, a) }
    // A path as an address (a name with a space or # in it too)
    function fileUrl(path) { return path ? "file://" + path.split("/").map(encodeURIComponent).join("/") : "" }
    function choosePicture() {
        waiting = "picture"
        TerminalApp.chooseFile("picture", qsTr("Choose a picture for behind the text"))
    }
    function setMode(m) { TerminalApp.background = m }
    Connections {
        target: TerminalApp
        function onFileChosen(purpose, path) {
            if (purpose !== pane.waiting) return
            pane.waiting = ""
            TerminalApp.picture = path
            TerminalApp.background = "picture"
        }
    }

    component Ring: Rectangle {
        anchors.fill: parent
        anchors.margins: -3
        radius: Theme.t.appRadius === 0 ? 0 : 10
        color: "transparent"
        border.width: 2
        border.color: Theme.c.accent
    }

    // Three lines of "text" on a small page, as the tiles show it
    component Lines: Item {
        property color ink: pane.pageFg
        property color ink2: pane.pageGreen
        anchors.fill: parent
        Rectangle { x: 6; y: 8; width: (parent.width - 12) * 0.72; height: 3; radius: 1; color: parent.ink }
        Rectangle { x: 6; y: 15; width: (parent.width - 12) * 0.44; height: 3; radius: 1; color: parent.ink2 }
        Rectangle { x: 6; y: 22; width: (parent.width - 12) * 0.6; height: 3; radius: 1; color: parent.ink }
    }

    // One choice: its little page over the label
    component BgTile: Item {
        id: tile
        property string value: ""
        property string label: ""
        property bool available: true
        default property alias picture: art.data
        readonly property bool on: pane.mode === value
        width: (pane.width - 4 * 7) / 5
        height: 80
        opacity: available ? 1 : 0.45
        activeFocusOnTab: available
        Accessible.role: Accessible.RadioButton
        Accessible.name: label
        Accessible.checked: on
        Keys.onReturnPressed: if (available) pane.setMode(value)
        Keys.onEnterPressed: if (available) pane.setMode(value)
        Keys.onSpacePressed: if (available) pane.setMode(value)

        Rectangle {
            anchors.fill: parent
            radius: pane.square ? 0 : 10
            color: tile.on ? pane.accSoft : (tileMouse.containsMouse && tile.available ? pane.c.hover : (pane.t.dark ? pane.alpha("#FFFFFF", 0.06) : pane.c.card))
            border.width: tile.on ? 2 : 1
            border.color: tile.on ? pane.c.accent : pane.c.cardBorder
        }
        Item {
            id: art
            x: 5; y: 5
            width: parent.width - 10; height: 44
            clip: true
        }
        Rectangle {   // the little page's edge, over its picture
            x: 5; y: 5
            width: parent.width - 10; height: 44
            radius: pane.square ? 0 : 4
            color: "transparent"
            border.width: 1
            border.color: pane.mono ? pane.c.text : pane.alpha(pane.pageFg, 0.15)
        }
        Text {
            x: 3; y: 54
            width: parent.width - 6
            horizontalAlignment: Text.AlignHCenter
            text: tile.label
            elide: Text.ElideRight
            color: pane.c.text
            font.family: pane.t.font; font.pixelSize: Theme.fs(10.5)
            font.weight: tile.on ? Font.DemiBold : Font.Medium
        }
        MouseArea {
            id: tileMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: tile.available
            cursorShape: Qt.PointingHandCursor
            onClicked: pane.setMode(tile.value)
        }
        Ring { visible: tile.activeFocus }
    }

    // A word on the left, a slider, its value on the right
    component SliderLine: Item {
        id: line
        property string label: ""
        property string valueText: ""
        property real value: 0
        property real from: 0
        property real to: 100
        property real step: 1
        signal dragged(real v)
        width: parent ? parent.width : 0
        height: 28
        Text {
            width: pane.labelW
            anchors.verticalCenter: parent.verticalCenter
            text: line.label
            elide: Text.ElideRight
            color: pane.c.text
            font.family: pane.t.font; font.pixelSize: Theme.fs(12.5)
        }
        ValueSlider {
            id: slider
            x: pane.labelW + 10
            width: parent.width - x - 62
            anchors.verticalCenter: parent.verticalCenter
            name: line.label
            value: line.value; from: line.from; to: line.to; step: line.step
            onMoved: (v) => line.dragged(v)
        }
        Text {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: 52
            horizontalAlignment: Text.AlignRight
            text: line.valueText
            textFormat: Text.PlainText
            color: pane.c.muted
            font.family: pane.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 }
        }
    }

    Column {
        id: col
        width: parent.width
        spacing: 11

        // ---- the five tiles
        Row {
            spacing: 7
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Behind the text")

            BgTile {
                value: "plain"; label: qsTr("Plain")
                Rectangle { anchors.fill: parent; color: pane.pageBg }
                Lines {}
            }
            BgTile {
                value: "see-through"; label: qsTr("See-through")
                available: !pane.basic
                Wallpaper { anchors.fill: parent }
                Rectangle { anchors.fill: parent; color: pane.pageBg; opacity: Math.min(0.8, pane.pageAlpha) }
                Lines {}
            }
            BgTile {
                value: "wallpaper"; label: qsTr("Wallpaper")
                Wallpaper { anchors.fill: parent }
                // Faded as the slider says, live
                Rectangle { anchors.fill: parent; color: pane.pageBg; opacity: TerminalApp.pictureFade / 100 }
                Lines {}
            }
            BgTile {
                value: "picture"; label: qsTr("Picture")
                Rectangle { anchors.fill: parent; color: pane.pageBg }
                Image {
                    anchors.fill: parent
                    source: pane.fileUrl(pane.picture)
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize.width: 160; sourceSize.height: 100
                }
                Rectangle { anchors.fill: parent; color: pane.pageBg; opacity: TerminalApp.pictureFade / 100 }
                Lines {}
            }
            BgTile {
                value: "gradient"; label: qsTr("Gradient")
                Rectangle {
                    anchors.fill: parent
                    // Mono: half and half, as one bit can show a gradient
                    gradient: Gradient {
                        GradientStop { position: 0; color: pane.pageBg }
                        GradientStop { position: pane.mono ? 0.5 : 1; color: pane.mono ? "#000000" : Qt.tint(pane.pageBg, pane.alpha(pane.look && pane.look.palette ? pane.look.palette[5] : "#C084FC", 0.35)) }
                        GradientStop { position: pane.mono ? 0.51 : 1; color: pane.mono ? "#FFFFFF" : Qt.tint(pane.pageBg, pane.alpha(pane.look && pane.look.palette ? pane.look.palette[5] : "#C084FC", 0.35)) }
                    }
                }
                Lines { ink: pane.mono ? "#FFFFFF" : pane.pageFg }
            }
        }
        Text {
            width: parent.width
            visible: pane.basic
            text: qsTr("See-through needs the Full or Balanced effects.")
            wrapMode: Text.Wrap
            color: pane.c.muted
            font.family: pane.t.font; font.pixelSize: Theme.fs(12)
        }

        // ---- the picture: which file, and another
        Rectangle {
            visible: pane.mode === "picture" || pane.mode === "wallpaper"
            width: parent.width
            height: 44
            radius: pane.square ? 0 : 8
            color: pane.c.card
            border.width: 1
            border.color: pane.c.cardBorder
            Item {
                id: thumb
                x: 9; anchors.verticalCenter: parent.verticalCenter
                width: 38; height: 26
                clip: true
                Wallpaper { anchors.fill: parent; visible: pane.mode === "wallpaper" }
                Image {
                    anchors.fill: parent
                    visible: pane.mode === "picture"
                    source: pane.mode === "picture" ? pane.fileUrl(pane.picture) : ""
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize.width: 96; sourceSize.height: 64
                }
                Rectangle {
                    anchors.fill: parent
                    radius: pane.square ? 0 : 4
                    color: "transparent"
                    border.width: 1
                    border.color: pane.mono ? pane.c.text : pane.alpha(pane.c.text, 0.12)
                }
            }
            Column {
                anchors.left: thumb.right; anchors.leftMargin: 10
                anchors.right: buttons.visible ? buttons.left : parent.right; anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    width: parent.width
                    // A file's name, as it is (left to right inside an Urdu line)
                    text: pane.mode === "wallpaper" ? qsTr("Your desktop’s wallpaper")
                        : pane.ownPicture ? "\u2068" + TerminalApp.picture.split("/").pop() + "\u2069" : Looks.hillsName(pane.picture)
                    elide: Text.ElideMiddle
                    color: pane.c.text
                    font.family: pane.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    text: pane.mode === "wallpaper" ? qsTr("Changes when the desktop’s does")
                        : pane.ownPicture ? "\u2068" + TerminalApp.displayPath(TerminalApp.picture.slice(0, TerminalApp.picture.lastIndexOf("/")) || "/") + "\u2069"
                        : qsTr("Comes with Terminal")
                    elide: Text.ElideMiddle
                    color: pane.c.muted
                    font.family: pane.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Row {
                id: buttons
                visible: pane.mode === "picture"
                anchors.right: parent.right; anchors.rightMargin: 9
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                // Back to Terminal's own hills, after a picture of the person's
                PushButton {
                    visible: pane.ownPicture
                    height: 28
                    fontSize: 12
                    text: qsTr("Use the hills")
                    onClicked: TerminalApp.picture = ""
                }
                PushButton {
                    height: 28
                    fontSize: 12
                    text: qsTr("Choose…")
                    onClicked: pane.choosePicture()
                }
            }
        }

        // ---- fade, soften, fit: for the wallpaper or a picture
        Column {
            visible: pane.pictured
            width: parent.width
            spacing: 2
            SliderLine {
                label: qsTr("Fade the picture")
                valueText: qsTr("%1%").arg(TerminalApp.pictureFade)
                from: 0; to: 90; step: 5
                value: TerminalApp.pictureFade
                onDragged: (v) => TerminalApp.pictureFade = Math.round(v)
            }
            SliderLine {
                label: qsTr("Soften")
                valueText: qsTr("%1 px").arg(TerminalApp.pictureSoften)
                from: 0; to: 20; step: 1
                value: TerminalApp.pictureSoften
                onDragged: (v) => TerminalApp.pictureSoften = Math.round(v)
            }
        }
        Item {
            id: fitLine
            visible: pane.pictured
            width: parent.width
            // The four choices go under the word when there's no room beside it (German, Dutch…)
            readonly property bool stack: fitChoice.width > width - pane.labelW - 10
            height: stack ? fitWord.implicitHeight + 4 + fitChoice.height + 4 : fitChoice.height + 4
            readonly property var options: [{ label: qsTr("Fill", "a picture: covers the whole background"), value: "fill" }, { label: qsTr("Fit"), value: "fit" },
                                            { label: qsTr("Tile"), value: "tile" }, { label: qsTr("Centre"), value: "centre" }]
            function step(d) {
                const i = options.findIndex(o => o.value === TerminalApp.pictureFit)
                TerminalApp.pictureFit = options[Math.max(0, Math.min(options.length - 1, i + d))].value
            }
            Text {
                id: fitWord
                width: fitLine.stack ? parent.width : pane.labelW
                y: fitLine.stack ? 0 : (parent.height - height) / 2
                text: qsTr("Fit")
                color: pane.c.text
                font.family: pane.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Item {
                id: fitBox
                x: fitLine.stack ? 0 : pane.labelW + 10
                y: fitLine.stack ? fitWord.implicitHeight + 4 : (parent.height - height) / 2
                width: fitChoice.width; height: fitChoice.height
                activeFocusOnTab: true
                Accessible.role: Accessible.PageTabList
                Accessible.name: qsTr("Fit")
                Keys.onLeftPressed: fitLine.step(-1)
                Keys.onRightPressed: fitLine.step(1)
                Segmented {
                    id: fitChoice
                    options: fitLine.options
                    current: TerminalApp.pictureFit
                    onPicked: (v) => TerminalApp.pictureFit = v
                }
                Ring { visible: fitBox.activeFocus }
            }
        }

        // ---- how easy the text is to read, across the page
        Rectangle {
            id: readCard
            readonly property var r: pane.readability
            readonly property bool good: !!r && r.minContrast >= 4.5
            readonly property color ink: pane.mono ? pane.c.text
                                       : good ? (pane.t.dark ? "#4ADE80" : pane.t.style === "unix" ? "#2F7D32" : pane.t.style === "gray" ? "#1E7B1E" : "#15803D")
                                       : (pane.t.dark ? "#FBBF24" : "#B45309")
            readonly property color fill: pane.mono ? pane.c.text : good ? (pane.t.dark ? "#22C55E" : "#16A34A") : "#F59E0B"
            visible: pane.pictured && !!r && !!r.curve && r.curve.length > 1
            width: parent.width
            height: readCol.height + 18
            radius: pane.square ? 0 : 8
            color: pane.mono ? "transparent" : pane.alpha(fill, pane.t.dark ? 0.14 : 0.12)
            border.width: pane.mono ? 1 : 0
            border.color: pane.c.text
            Accessible.role: Accessible.StaticText
            Accessible.name: readTitle.text + ". " + readRatio.text

            Column {
                id: readCol
                x: 10; y: 9
                width: parent.width - 20
                spacing: 6
                Item {
                    width: parent.width
                    height: Math.max(readTitle.implicitHeight, 16)
                    PathIcon {
                        id: readMark
                        anchors.verticalCenter: parent.verticalCenter
                        size: 15; lineWidth: 2.6
                        path: readCard.good ? "M5 12.5l4.5 4.5L19 7.5" : "M12 4l9 16H3z M12 10v4 M12 17.2v0.1"
                        color: readCard.ink
                    }
                    Text {
                        id: readTitle
                        anchors.left: readMark.right; anchors.leftMargin: 7
                        anchors.right: readRatio.left; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: readCard.good ? qsTr("Easy to read everywhere") : qsTr("Hard to read in places")
                        elide: Text.ElideRight
                        color: readCard.ink
                        font.family: pane.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text {
                        id: readRatio
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        // (the ratio stays left to right inside an Urdu line)
                        text: readCard.r ? qsTr("lowest contrast %1").arg("\u2066" + Number(readCard.r.minContrast).toFixed(1) + " : 1\u2069") : ""
                        color: readCard.ink
                        font.family: pane.t.font; font.pixelSize: Theme.fs(11.5); font.features: { "tnum": 1 }
                    }
                }
                // Contrast from one side of the page to the other; the dashes are the least Zirah allows
                Item {
                    id: chart
                    width: parent.width
                    height: 34
                    readonly property var values: readCard.r && readCard.r.curve ? readCard.r.curve : []
                    readonly property real peak: Math.max(12.5, Math.max.apply(null, values.length ? values : [0]) * 1.1)
                    function yOf(v) { return height - 2 - Math.max(0, Math.min(v, peak)) / peak * (height - 4) }
                    readonly property string line: {
                        if (values.length < 2) return ""
                        const st = width / (values.length - 1)
                        return "M" + values.map((v, i) => (i * st).toFixed(1) + " " + yOf(v).toFixed(1)).join(" L")
                    }
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("Contrast of the text across the page, with the lowest Zirah allows")
                    Rectangle {
                        anchors.fill: parent
                        radius: pane.square ? 0 : 3
                        color: pane.mono ? "transparent" : pane.alpha(pane.t.dark ? "#FFFFFF" : "#0F172A", 0.04)
                    }
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        visible: chart.line !== ""
                        ShapePath {   // under the line
                            strokeColor: "transparent"
                            fillColor: pane.mono ? "transparent" : pane.alpha(readCard.fill, 0.18)
                            PathSvg { path: chart.line === "" ? "" : chart.line + " L" + chart.width + " " + chart.height + " L0 " + chart.height + " Z" }
                        }
                        ShapePath {   // 4.5 : 1, the least
                            strokeColor: readCard.ink
                            strokeWidth: 1
                            strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]
                            fillColor: "transparent"
                            PathSvg { path: "M0 " + chart.yOf(4.5).toFixed(1) + " H" + chart.width }
                        }
                        ShapePath {
                            strokeColor: readCard.ink
                            strokeWidth: 1.8
                            fillColor: "transparent"
                            joinStyle: ShapePath.RoundJoin
                            PathSvg { path: chart.line }
                        }
                    }
                }
                Text {
                    width: parent.width
                    text: {
                        const r = readCard.r
                        let s = qsTr("Zirah fades the picture more only where it gets too bright.")
                        if (r && typeof r.before === "number" && r.before < r.minContrast - 0.05)
                            s += " " + qsTr("Without that, the lowest would be %1.").arg("\u2066" + Number(r.before).toFixed(1) + " : 1\u2069")
                        return s
                    }
                    wrapMode: Text.Wrap
                    color: pane.c.muted
                    font.family: pane.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
        Text {
            width: parent.width
            visible: pane.mono && pane.pictured
            text: qsTr("In Mono the picture becomes line art.")
            wrapMode: Text.Wrap
            color: pane.c.muted
            font.family: pane.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
