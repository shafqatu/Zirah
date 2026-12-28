import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Wallpaper: the picture behind your windows, large, on a
// screen with the theme's top bar and dock; beside it every theme with the
// picture it shows (each theme keeps its own). Then the pictures in groups:
// the theme's own (and its pattern), Modern, Classic and Technology (for every
// theme; the classic themes show them redrawn in their colours), yours (drop
// them here), and More pictures: a shelf of Zirah's pictures that aren't in
// the image but on zirah.org, each fetched when someone presses Get
// (morepictures.h), after which it joins its group; and changing the picture
// by itself, through one group.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#0EA5E9"
    readonly property var hue: Paint.hue(hueColor, t, c)
    property string theme: Appearance.theme
    readonly property var pictures: Theme.wallpapers[theme] || []
    // What a theme shows now: an id, a path, or "pattern"
    function chosenFor(th) {
        const v = (Appearance.wallpapers || {})[th] || ""
        // A picture this Zirah no longer has (0.9.10's are on the shelf now): the
        // desktop shows the theme's own, as the shell does
        if (v === "" || !known(th, v)) return Theme.defaultWallpaper(th) || "pattern"
        return v
    }
    function known(th, v) {
        if (v === "pattern" || v.startsWith("/")) return true
        if ((Theme.wallpapers[th] || []).some((x) => x.id === v)) return true
        return groups.some((g) => g.pictures.some((p) => shown(p.id, styleOf(th)) === v))
    }
    readonly property string chosen: chosenFor(theme)
    function source(v) {
        if (!v || v === "pattern") return ""
        return v.startsWith("/") ? "file://" + v : "file:///usr/share/zirah/wallpapers/" + v + ".webp"
    }
    function nameOf(th, v) {
        if (v === "pattern") return qsTr("%1’s own pattern").arg(th)
        if (v.startsWith("/")) {
            const m = shelfOf(v)
            if (m) return say(m.name)
            const own = page.own.find((o) => o.path === v)
            return own ? own.name : v.split("/").pop()
        }
        const p = (Theme.wallpapers[th] || []).find((x) => x.id === v)
        if (p) return p.name
        const g = pictureOf(v, styleOf(th))
        return g ? say(g.name) : v
    }

    // ---- The groups (index.json): Modern, Classic, Technology, for every theme
    readonly property var groups: WallpaperIndex.groups || []
    // A theme with a style of its own shows them redrawn in its colours: "<style>-<id>"
    function styleOf(th) { return (WallpaperIndex.styles || {})[th] || "" }
    readonly property string style: styleOf(theme)
    function shown(id, st) { const s = st === undefined ? page.style : st; return s !== "" ? s + "-" + id : id }
    function pictureOf(v, st) {
        if (v.startsWith("/")) return shelfOf(v)
        for (const g of groups) for (const p of g.pictures) if (shown(p.id, st) === v) return p
        return null
    }
    function groupOf(v) {
        if (v.startsWith("/")) { const m = shelfOf(v); return m ? m.group : "mine" }
        for (const g of groups) if (g.pictures.some((p) => shown(p.id) === v)) return g.id
        return "theme"
    }
    // The group on show: the one with the picture in use, until another is picked
    property string group: ""
    onThemeChanged: group = ""
    readonly property string showing: group !== "" ? group : groupOf(chosen)
    readonly property var showingGroup: groups.find((g) => g.id === showing) || null
    readonly property var groupChoices: [{ label: qsTr("For %1").arg(theme), value: "theme" }]
        .concat(groups.map((g) => ({ label: say(g.name), value: g.id })))
        .concat([{ label: qsTr("Your pictures"), value: "mine" }, { label: qsTr("More pictures"), value: "more" }])
    // ---- More pictures: the shelf (morepictures.h), and the ones fetched from it
    readonly property var more: MorePictures.pictures
    function shelfOf(path) { const id = MorePictures.idOf(path); return id !== "" ? (more.find((m) => m.id === id) || null) : null }
    // The themes that showed this picture before it moved to the shelf (their
    // choice is kept, so it comes back when it's fetched)
    function hadIn(id) {
        const saved = Appearance.wallpapers || {}
        return Theme.themeList.map((x) => x.name).filter((th) => saved[th] === shown(id, styleOf(th)))
    }
    function groupName(id) { const g = groups.find((x) => x.id === id); return g ? say(g.name) : "" }
    function megabytes(bytes) {
        const mb = Math.max(0.1, bytes / 1e6)
        return qsTr("%1 MB").arg(Say.digits(mb < 10 ? Qt.locale().toString(mb, "f", 1) : String(Math.round(mb))))
    }
    Connections {
        target: MorePictures
        function onGot(id) {
            const m = page.more.find((x) => x.id === id)
            if (!m) return
            const back = page.hadIn(id)
            for (const th of back) ControlPanel.setWallpaper(th, MorePictures.path(id, page.styleOf(th)))
            // "On the desktop" only when it's the theme in use that had it
            if (page.host) page.host.toast(back.includes(page.theme) ? qsTr("%1 is back on the desktop.").arg(page.say(m.name))
                                                        : qsTr("%1 is in %2 now.").arg(page.say(m.name)).arg(page.groupName(m.group)))
        }
        function onFailed(id, why) { if (page.host) page.host.toast(why) }
    }
    function removeShelf(m) {
        host.confirm.ask(qsTr("Remove “%1” from this computer?").arg(say(m.name)),
                         qsTr("You can get it again from More pictures. Themes that show it go back to their own picture."),
                         qsTr("Remove"), () => {
                             for (const th of Theme.themeList.map((x) => x.name))
                                 if ((Appearance.wallpapers || {})[th] === MorePictures.path(m.id, page.styleOf(th))) ControlPanel.setWallpaper(th, "")
                             if (!MorePictures.remove(m.id)) host.toast(qsTr("That picture couldn't be removed."))
                         })
    }
    // index.json's words, in the person's language
    readonly property var words: ({
        "Modern": qsTr("Modern"), "Classic": qsTr("Classic"), "Technology": qsTr("Technology"),
        "Dusk": qsTr("Dusk"), "Aurora": qsTr("Aurora"), "Paper hills": qsTr("Paper hills"), "Bloom": qsTr("Bloom"), "Tide": qsTr("Tide"), "Prism": qsTr("Prism"),
        "The Great Wave": qsTr("The Great Wave"), "Evening Snow at Kanbara": qsTr("Evening Snow at Kanbara"), "Wheat Field with Cypresses": qsTr("Wheat Field with Cypresses"),
        "Water Lilies": qsTr("Water Lilies"), "The Oxbow": qsTr("The Oxbow"), "Carpet of vines and blossoms": qsTr("Carpet of vines and blossoms"),
        "Circuit": qsTr("Circuit"), "Wafer": qsTr("Wafer"), "Contours": qsTr("Contours"), "Signal": qsTr("Signal"),
        "Earthrise": qsTr("Earthrise"), "Earthset": qsTr("Earthset"), "Kashmir or Lahore": qsTr("Kashmir or Lahore"),
        "Waves": qsTr("Waves"), "Vestrahorn": qsTr("Vestrahorn"), "Stokksnes, Iceland": qsTr("Stokksnes, Iceland"),
        "Kluane": qsTr("Kluane"), "Kluane National Park, Yukon, Canada": qsTr("Kluane National Park, Yukon, Canada"),
        "Ama Dablam": qsTr("Ama Dablam"), "Sagarmatha National Park, Nepal": qsTr("Sagarmatha National Park, Nepal"),
        "Boats on Lake Braies": qsTr("Boats on Lake Braies"),
        "Driving Home the Flock": qsTr("Driving Home the Flock"), "Naples": qsTr("Naples"), "The Severn at Shrewsbury": qsTr("The Severn at Shrewsbury"),
        "Lake Braies": qsTr("Lake Braies"), "Lago di Braies, Italy": qsTr("Lago di Braies, Italy"),
        "Hills of Yili": qsTr("Hills of Yili"), "Yili, Xinjiang, China": qsTr("Yili, Xinjiang, China"),
        "Melchsee-Frutt": qsTr("Melchsee-Frutt"), "Obwalden, Switzerland": qsTr("Obwalden, Switzerland"),
        "Glenfinnan Viaduct": qsTr("Glenfinnan Viaduct"), "Glenfinnan, Scotland": qsTr("Glenfinnan, Scotland"),
        "High Coast Bridge": qsTr("High Coast Bridge"), "Högakusten, Sweden": qsTr("Högakusten, Sweden"),
        "Xinghai Bay Bridge": qsTr("Xinghai Bay Bridge"), "Dalian, China": qsTr("Dalian, China"),
        "Hills under the stars": qsTr("Hills under the stars"), "Near Mashhad, Iran": qsTr("Near Mashhad, Iran"),
        "Workstation": qsTr("Workstation"), "Plasma ball": qsTr("Plasma ball"), "Leaf up close": qsTr("Leaf up close"),
        "Green drops": qsTr("Green drops"), "Blue spheres": qsTr("Blue spheres"), "Equations": qsTr("Equations")
    })
    function say(english) { return words[english] || english }
    // Under a painting's, a photograph's or NASA's picture: who made it, or where
    function byline(p) {
        if (p.maker) return p.maker
        if (p.place) return say(p.place)
        if (p.photographer) return p.photographer
        if (p.mission) return qsTr("NASA, %1").arg(p.mission)
        return ""
    }
    function about(p) { aboutSheet.show(p, p.dir ? MorePictures.path(p.id, page.style) : shown(p.id)) }
    WallpaperAbout { id: aboutSheet; host: page.host; page: page }
    // From elsewhere: "wallpaper/modern" opens a group (theme, modern, classic,
    // technology, mine, more), "wallpaper/flock" a picture's group and its
    // About, "wallpaper/dusk" (on the shelf) the shelf, or its group once fetched
    function openSub(s) {
        if (s === "theme" || s === "mine" || s === "more" || groups.some((g) => g.id === s)) { group = s; return }
        for (const g of groups) {
            const p = g.pictures.find((x) => x.id === s)
            if (p) { group = g.id; if ((p.whole || "") !== "") about(p); return }
        }
        const m = more.find((x) => x.id === s)
        if (m) group = m.have ? m.group : "more"
    }
    onHostChanged: if (host && host.subPage) Qt.callLater(() => page.openSub(host.subPage))
    function choose(v) { ControlPanel.setWallpaper(theme, v) }
    readonly property var themeTokens: Theme.build(theme, Theme.level, "", "", "", Appearance.dark)
    readonly property int columns: width > 620 ? 4 : 3

    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Tick: Rectangle {
        property bool on
        width: 18; height: 18; radius: page.c.square ? 0 : 9
        color: on ? (page.c.mono ? page.c.text : page.c.accent) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: on ? 0 : 1.5; border.color: page.c.mono ? page.c.text : Paint.alpha(page.c.text, 0.35)
        Text { anchors.centerIn: parent; visible: parent.on; text: "✓"; color: page.c.mono ? page.c.bg : page.t.onAccent; font.pixelSize: 11; font.bold: true }
    }
    // A theme's own pattern, drawn: its blobs, gradient, stripes or checks
    component Wall: Item {
        id: wall
        property var th
        clip: true
        Rectangle { anchors.fill: parent; color: wall.th.wall }
        Rectangle {
            visible: wall.th.wallKind === "gradient"
            anchors.fill: parent
            gradient: Gradient { GradientStop { position: 0; color: wall.th.wall } GradientStop { position: 1; color: wall.th.wall2 } }
        }
        Canvas {
            visible: wall.th.wallKind === "stripes" || wall.th.wallKind === "checker"
            anchors.fill: parent
            readonly property string key: wall.th.wallKind + wall.th.wall + wall.th.wall2 + width + "x" + height
            onKeyChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.fillStyle = String(wall.th.wall); ctx.fillRect(0, 0, width, height)
                ctx.fillStyle = String(wall.th.wall2)
                if (wall.th.wallKind === "checker") {
                    const s = width > 300 ? 4 : 3
                    for (let y = 0; y < height; y += s)
                        for (let x = ((y / s) % 2) * s; x < width; x += 2 * s) ctx.fillRect(x, y, s, s)
                } else {
                    const band = width > 300 ? 4 : 3
                    ctx.save(); ctx.translate(width / 2, height / 2); ctx.rotate(-Math.PI / 4)
                    const span = Math.max(width, height) * 1.5
                    for (let x = -span; x < span; x += 2 * band) ctx.fillRect(x, -span, band, 2 * span)
                    ctx.restore()
                }
            }
        }
        Item {
            anchors.fill: parent
            visible: wall.th.blobs.length >= 4
            Rectangle { x: -parent.width * 0.06; y: parent.height * 0.46; width: parent.width * 0.46; height: width; radius: width / 2; color: wall.th.blobs[0] || "transparent"; opacity: wall.th.blobOp }
            Rectangle { x: parent.width * 0.7; y: -parent.height * 0.2; width: parent.width * 0.4; height: width; radius: width / 2; color: wall.th.blobs[1] || "transparent"; opacity: wall.th.blobOp }
            Rectangle { x: parent.width * 0.76; y: parent.height * 0.62; width: parent.width * 0.33; height: width; radius: width / 2; color: "transparent"
                        border.width: width * 0.12; border.color: wall.th.blobs[2] || "transparent"; opacity: wall.th.blobOp }
            Rectangle { x: parent.width * 0.43; y: parent.height * 0.8; width: parent.width * 0.22; height: width; radius: width / 2; color: wall.th.blobs[3] || "transparent"; opacity: wall.th.blobOp }
        }
    }
    // A wallpaper: Zirah's picture, yours, or the theme's pattern
    component Shot: Item {
        id: shot
        property var th
        property string value
        property int pixels: 368
        clip: true
        Wall { anchors.fill: parent; th: shot.th }
        Image {
            anchors.fill: parent
            visible: status === Image.Ready
            source: page.source(shot.value)
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            sourceSize.width: shot.pixels; sourceSize.height: Math.round(shot.pixels * 0.625)
        }
    }

    // ---- The picture, large ------------------------------------------------------
    PageHero {
        width: parent.width
        hue: page.hueColor
        padding: 18
        Row {
            width: parent.width
            spacing: 22
            Column {
                id: monitor
                width: Math.round(parent.width * 0.56)
                Rectangle {
                    width: parent.width; height: Math.round(width * 0.625)
                    radius: page.c.square ? 0 : 10
                    color: page.c.mono ? page.c.text : page.t.bevel ? "#2A2D38" : "#1E293B"
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("%1 on %2").arg(page.nameOf(page.theme, page.chosen)).arg(page.theme)
                    Item {
                        id: screen
                        anchors.fill: parent
                        anchors.margins: page.c.mono ? 2 : page.c.square ? 3 : 5
                        clip: true
                        Shot { anchors.fill: parent; th: page.themeTokens; value: page.chosen; pixels: 1280 }
                        // The theme's top bar and dock over it
                        Rectangle {
                            width: parent.width; height: 11
                            color: page.themeTokens.barSolid; opacity: 0.94
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.themeTokens.barBorder }
                            Text { x: 6; anchors.verticalCenter: parent.verticalCenter; text: "●"; color: page.themeTokens.barText; font.pixelSize: 6 }
                            Text { anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter; text: "9:41"
                                   color: page.themeTokens.barText; font.family: page.themeTokens.font; font.pixelSize: 7; font.weight: Font.DemiBold }
                        }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                            width: dockRow.width + 12; height: 24
                            radius: page.themeTokens.dockRadius ? Math.round(page.themeTokens.dockRadius * 0.6) : 0
                            color: page.themeTokens.dockSolid
                            border.width: 1; border.color: page.themeTokens.dockBorder
                            opacity: 0.94
                            Row {
                                id: dockRow; anchors.centerIn: parent; spacing: 4
                                Repeater {
                                    model: ["#3B82F6", "#F59E0B", "#10B981", "#EC4899", "#64748B", "#8B5CF6"]
                                    delegate: Rectangle {
                                        required property string modelData
                                        width: 15; height: 15; radius: page.themeTokens.tileRadius ? 4 : 0
                                        color: page.themeTokens.style === "mono" ? "#FFFFFF" : modelData
                                        border.width: page.themeTokens.style === "mono" || page.themeTokens.bevel ? 1 : 0; border.color: "#000000"
                                    }
                                }
                            }
                        }
                    }
                }
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 40; height: 11; color: page.c.mono ? page.c.text : page.t.bevel ? "#3A3E4A" : "#334155" }
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 130; height: 5; radius: page.c.square ? 0 : 2.5; color: page.c.mono ? page.c.text : page.t.bevel ? "#3A3E4A" : "#334155" }
            }
            Column {
                width: parent.width - monitor.width - 22
                spacing: 10
                Column {
                    width: parent.width
                    spacing: 3
                    Text { text: qsTr("WALLPAPER · %1").arg(page.theme.toUpperCase()); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                           text: page.nameOf(page.theme, page.chosen); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold }
                    Rectangle {
                        width: nowText.implicitWidth + 22; height: 22; radius: page.c.square ? 0 : 11
                        color: page.c.mono ? page.c.bg : page.theme === Appearance.theme ? Paint.alpha(page.c.ok, 0.14) : Paint.alpha(page.c.text, 0.06)
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        Rectangle { x: 9; anchors.verticalCenter: parent.verticalCenter; width: 6; height: 6; radius: page.c.square ? 0 : 3
                                    color: page.theme === Appearance.theme ? (page.c.mono ? page.c.text : page.c.ok) : page.c.muted }
                        Text { id: nowText; x: 19; anchors.verticalCenter: parent.verticalCenter
                               text: page.theme === Appearance.theme ? qsTr("On the desktop now") : qsTr("When you switch to %1").arg(page.theme)
                               color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium }
                    }
                    // A museum's or NASA's picture: the whole work, who made it, whose it is
                    Text {
                        id: aboutLink
                        readonly property var pic: page.pictureOf(page.chosen)
                        visible: pic !== null && (pic.whole || "") !== ""
                        topPadding: 5
                        text: qsTr("About this picture")
                        color: page.c.mono ? page.c.text : page.hue.ink
                        font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        font.underline: aboutMouse.containsMouse || activeFocus
                        activeFocusOnTab: visible
                        Keys.onReturnPressed: page.about(pic)
                        Keys.onSpacePressed: page.about(pic)
                        MouseArea { id: aboutMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.about(aboutLink.pic) }
                        Accessible.role: Accessible.Button; Accessible.name: text
                        Accessible.onPressAction: page.about(pic)
                    }
                }
                Text { text: qsTr("Each theme keeps its own"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; topPadding: 2 }
                Grid {
                    id: themeGrid
                    width: parent.width
                    columns: 3
                    spacing: 8
                    Accessible.role: Accessible.PageTabList
                    Accessible.name: qsTr("Theme")
                    Repeater {
                        model: Theme.themeList
                        delegate: Rectangle {
                            id: thTile
                            required property var modelData
                            readonly property bool on: page.theme === modelData.name
                            readonly property var th: Theme.build(modelData.name, Theme.level, "", "", "", Appearance.dark)
                            width: (themeGrid.width - 16) / 3; height: thPic.height + 26
                            radius: page.c.itemRadius
                            color: on ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, page.t.dark ? 0.16 : 0.07))
                                      : thMouse.containsMouse ? Paint.mix(page.c.mono ? page.c.bg : page.c.card, page.c.text, 0.04) : (page.c.mono ? page.c.bg : page.c.card)
                            border.width: on ? 2 : 1
                            border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.cardBorder
                            Shot {
                                id: thPic
                                x: 4; y: 4; width: parent.width - 8; height: Math.round(width * 0.58)
                                th: thTile.th
                                value: page.chosenFor(thTile.modelData.name)
                                pixels: 200
                                Rectangle { visible: thTile.modelData.name === Appearance.theme; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 3
                                            width: 8; height: 8; radius: page.c.square ? 0 : 4; color: page.c.mono ? page.c.text : page.c.ok; border.width: 1; border.color: "#FFFFFF" }
                            }
                            Text {
                                x: 6; y: thPic.y + thPic.height + 4; width: parent.width - 12
                                elide: Text.ElideRight; horizontalAlignment: Text.AlignHCenter
                                text: thTile.modelData.name; color: page.c.text
                                font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: thTile.on ? Font.DemiBold : Font.Normal
                            }
                            MouseArea { id: thMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.theme = thTile.modelData.name }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.name
                            Accessible.checked: on
                        }
                    }
                }
                Small { width: parent.width; text: qsTr("The green dot is the theme in use. Pick another to change its picture before you switch.") }
            }
        }
    }

    // One picture to pick: Zirah's, the theme's pattern, or one of yours
    component PictureTile: Rectangle {
        id: option
        property string value: ""
        property string name: ""
        property string sub: ""
        property bool removable: false
        property bool adder: false
        property var info: null              // a museum's or NASA's picture: About this picture
        readonly property bool on: !adder && value === page.chosen
        width: (page.width - 32 - (page.columns - 1) * 10) / page.columns
        height: pic.height + (sub !== "" ? 46 : 34)
        radius: page.c.itemRadius
        color: on ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, page.t.dark ? 0.16 : 0.07))
                  : mouse.containsMouse ? Paint.mix(page.c.mono ? page.c.bg : page.c.card, page.c.text, 0.04) : (adder ? "transparent" : (page.c.mono ? page.c.bg : page.c.card))
        border.width: on ? 2 : adder ? 1.5 : 1
        border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : adder ? page.c.divider : page.c.cardBorder
        Accessible.role: adder ? Accessible.Button : Accessible.RadioButton
        Accessible.name: name
        Accessible.checked: on
        activeFocusOnTab: true
        Keys.onReturnPressed: adder ? page.addFromPicker() : page.choose(value)
        Keys.onSpacePressed: adder ? page.addFromPicker() : page.choose(value)
        Keys.onPressed: (e) => { if (e.key === Qt.Key_I && info !== null) { page.about(info); e.accepted = true } }
        Item {
            id: pic
            x: 6; y: 6; width: parent.width - 12; height: Math.round(width * 0.6)
            Rectangle {
                anchors.fill: parent
                visible: option.adder
                radius: Math.max(0, page.c.itemRadius - 2)
                color: page.c.mono ? page.c.bg : page.hue.wash
                Column {
                    anchors.centerIn: parent
                    spacing: 6
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 36; height: 36; radius: page.c.square ? 0 : 18
                        color: page.c.mono ? page.c.bg : page.hue.soft
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2.2; path: "M12 5v14 M5 12h14"; color: page.hue.ink }
                    }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("or drop them here"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                }
            }
            Shot {
                visible: !option.adder
                anchors.fill: parent
                th: page.themeTokens
                value: option.adder ? "" : option.value
            }
        }
        Column {
            x: 9; y: pic.y + pic.height + 7
            width: parent.width - 18 - (option.adder ? 0 : 22)
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: option.name
                color: option.adder ? (page.c.mono ? page.c.text : page.c.accent) : page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: option.on || option.adder ? Font.DemiBold : Font.Medium
            }
            Text { visible: option.sub !== ""; width: parent.width; elide: Text.ElideRight; text: option.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
        }
        Tick { visible: !option.adder; on: option.on; anchors.right: parent.right; anchors.rightMargin: 8; y: pic.y + pic.height + 8; width: 16; height: 16 }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: option.adder ? page.addFromPicker() : page.choose(option.value)
        }
        // About this picture
        Rectangle {
            id: infoButton
            visible: option.info !== null
            x: parent.width - width - 12; y: 12
            width: 24; height: 24; radius: page.c.square ? 0 : 12
            color: page.c.mono ? page.c.bg : infoMouse.containsMouse ? (page.t.dark ? "#3A3A40" : "#FFFFFF") : Qt.rgba(0, 0, 0, 0.42)
            border.width: page.c.mono || infoMouse.containsMouse ? 1 : 0; border.color: page.c.mono ? page.c.text : page.c.cardBorder
            PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.2; path: "M12 10.5v7 M12 6.6v.1"
                       color: page.c.mono || infoMouse.containsMouse ? page.c.text : "#FFFFFF" }
            MouseArea { id: infoMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.about(option.info) }
            HoverTip { target: infoButton; hovered: infoMouse.containsMouse; text: qsTr("About this picture") }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("About %1").arg(option.name)
            Accessible.onPressAction: page.about(option.info)
        }
        // Remove one of yours (it goes to the Trash)
        Rectangle {
            id: removeButton
            visible: option.removable && (mouse.containsMouse || removeMouse.containsMouse)
            x: parent.width - width - 12; y: 12
            width: 26; height: 26; radius: page.c.square ? 0 : 13
            color: page.c.mono ? page.c.bg : page.t.dark ? "#26262A" : "#FFFFFF"
            border.width: 1; border.color: page.c.cardBorder
            PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.4; path: "M6 6l12 12 M18 6L6 18"; color: page.c.text }
            MouseArea { id: removeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: page.removeOwn(option.value, option.name) }
            HoverTip { target: removeButton; hovered: removeMouse.containsMouse; text: qsTr("Remove") }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Remove %1").arg(option.name)
        }
    }

    // One picture on the More pictures shelf: Get it, see it come, or use it
    component ShelfTile: Rectangle {
        id: shelf
        property var pic
        readonly property bool got: pic.have === true
        readonly property string step: pic.state || ""          // "" | waiting | getting | failed
        readonly property bool had: page.hadIn(pic.id).length > 0
        readonly property string usedAs: got ? MorePictures.path(pic.id, page.style) : ""
        readonly property bool on: got && usedAs === page.chosen
        width: (page.width - 32 - (page.columns - 1) * 10) / page.columns
        height: shelfPic.height + 96
        radius: page.c.itemRadius
        color: on ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, page.t.dark ? 0.16 : 0.07))
                  : shelfMouse.containsMouse && got ? Paint.mix(page.c.mono ? page.c.bg : page.c.card, page.c.text, 0.04) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: on ? 2 : 1
        border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.cardBorder
        Accessible.role: got ? Accessible.RadioButton : Accessible.Grouping
        Accessible.name: page.say(pic.name)
        Accessible.checked: on
        activeFocusOnTab: got
        Keys.onReturnPressed: if (got) page.choose(usedAs)
        Keys.onSpacePressed: if (got) page.choose(usedAs)
        MouseArea {
            id: shelfMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: shelf.got ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: if (shelf.got) page.choose(shelf.usedAs)
        }
        Item {
            id: shelfPic
            x: 6; y: 6; width: parent.width - 12; height: Math.round(width * 0.6)
            clip: true
            Image {
                anchors.fill: parent
                // Once here, as this theme shows it; until then, the small one in the image
                source: shelf.got ? "file://" + shelf.usedAs : "file:///usr/share/zirah/wallpapers/more/" + shelf.pic.id + ".webp"
                sourceSize.width: 480; sourceSize.height: 300
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                opacity: shelf.got ? 1 : 0.92
            }
            // It was this theme's (or another's) picture before 0.9.11
            Rectangle {
                visible: shelf.had && !shelf.got
                x: 6; y: 6
                width: hadText.implicitWidth + 14; height: 20; radius: page.c.square ? 0 : 10
                color: page.c.mono ? page.c.bg : Qt.rgba(0, 0, 0, 0.55)
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                Text { id: hadText; anchors.centerIn: parent; text: qsTr("You had this one"); color: page.c.mono ? page.c.text : "#FFFFFF"
                       font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
            }
            // Remove it from this computer (it can be fetched again)
            Rectangle {
                id: shelfRemove
                visible: shelf.got && (shelfMouse.containsMouse || shelfRemoveMouse.containsMouse)
                anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 6
                width: 26; height: 26; radius: page.c.square ? 0 : 13
                color: page.c.mono ? page.c.bg : page.t.dark ? "#26262A" : "#FFFFFF"
                border.width: 1; border.color: page.c.cardBorder
                PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.4; path: "M6 6l12 12 M18 6L6 18"; color: page.c.text }
                MouseArea { id: shelfRemoveMouse; anchors.fill: parent; hoverEnabled: true; onClicked: page.removeShelf(shelf.pic) }
                HoverTip { target: shelfRemove; hovered: shelfRemoveMouse.containsMouse; text: qsTr("Remove") }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Remove %1").arg(page.say(shelf.pic.name))
            }
        }
        Column {
            x: 9; y: shelfPic.y + shelfPic.height + 7
            width: parent.width - 18
            spacing: 1
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: page.say(shelf.pic.name)
                color: page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: shelf.on ? Font.DemiBold : Font.Medium
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: page.groupName(shelf.pic.group) + " · " + page.megabytes(shelf.pic.bytes)
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
            }
        }
        // What can be done with it now
        Item {
            x: 9; width: parent.width - 18
            y: shelf.height - height - 8
            height: 30
            PushButton {
                id: shelfGet
                visible: shelf.step === "" && !shelf.got || shelf.step === "failed"
                anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                text: shelf.step === "failed" ? qsTr("Try again") : shelf.had ? qsTr("Get it back") : qsTr("Get")
                primary: shelf.step !== "failed"
                fontSize: 12; padding: 12
                onClicked: MorePictures.get(shelf.pic.id)
                Accessible.name: qsTr("Get %1").arg(page.say(shelf.pic.name))
            }
            Text {
                visible: shelf.step === "failed"
                anchors.verticalCenter: parent.verticalCenter
                x: shelfGet.width + 8; width: parent.width - x
                text: shelf.pic.error || ""
                color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            }
            // Coming in (or waiting for the one before it)
            Row {
                visible: shelf.step === "getting" || shelf.step === "waiting"
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                spacing: 8
                Column {
                    width: parent.width - 34
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Text {
                        text: shelf.step === "waiting" ? qsTr("Waiting…")
                              : qsTr("Getting… %1%").arg(Say.number(shelf.pic.bytes > 0 ? Math.floor(100 * shelf.pic.done / shelf.pic.bytes) : 0))
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                    }
                    ProgressLine {
                        width: parent.width; height: 6
                        value: shelf.step === "waiting" ? 0 : shelf.pic.bytes > 0 ? shelf.pic.done / shelf.pic.bytes : -1
                        name: page.say(shelf.pic.name)
                    }
                }
                Rectangle {
                    id: stopButton
                    width: 26; height: 26; radius: page.c.square ? 0 : 13
                    anchors.verticalCenter: parent.verticalCenter
                    color: stopMouse.containsMouse ? Paint.mix(page.c.card, page.c.text, 0.08) : "transparent"
                    border.width: 1; border.color: page.c.cardBorder
                    PathIcon { anchors.centerIn: parent; size: 11; lineWidth: 2.4; path: "M6 6l12 12 M18 6L6 18"; color: page.c.text }
                    MouseArea { id: stopMouse; anchors.fill: parent; hoverEnabled: true; onClicked: MorePictures.cancel(shelf.pic.id) }
                    HoverTip { target: stopButton; hovered: stopMouse.containsMouse; text: qsTr("Stop") }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Stop getting %1").arg(page.say(shelf.pic.name))
                }
            }
            // Here: it's in its group, and a click uses it
            Row {
                visible: shelf.got && shelf.step === ""
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Tick { on: shelf.on; width: 16; height: 16; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: shelf.on ? qsTr("On the desktop") : qsTr("In %1 · click to use").arg(page.groupName(shelf.pic.group))
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
    }

    function addFromPicker() {
        const list = ControlPanel.pictures()
        if (!list.length) { host.toast(qsTr("No pictures in Pictures, Downloads or Desktop yet. You can also drop pictures here.")); return }
        host.picker.open(qsTr("Add a picture to your wallpapers"), list.map(p => ({ value: p.path, label: p.name, sub: p.folder })), "",
                         (v) => page.addPaths([v]))
    }
    function addPaths(paths) {
        const r = ControlPanel.addWallpapers(paths)
        if (r.added.length) choose(r.added[r.added.length - 1])
        if (r.error) host.toast(r.error)
        else if (r.added.length > 1) host.toast(qsTr("%1 pictures added to your wallpapers.").arg(r.added.length))
    }
    function removeOwn(path, name) {
        host.confirm.ask(qsTr("Remove “%1” from your wallpapers?").arg(name),
                         qsTr("It goes to the Trash. Themes that show it go back to their own picture."),
                         qsTr("Remove"), () => {
                             for (const th of Theme.themeList.map(x => x.name))
                                 if ((Appearance.wallpapers || {})[th] === path) ControlPanel.setWallpaper(th, "")
                             const why = ControlPanel.removeWallpaper(path)
                             if (why) host.toast(why)
                         })
    }
    readonly property var own: ControlPanel.wallpapersRevision >= 0 ? ControlPanel.ownWallpapers() : []

    // ---- The pictures, in groups ------------------------------------------------------
    Card {
        id: groupCard
        width: parent.width
        padding: 16
        spacing: 12
        // Pictures dropped on the card (from Files or the desktop) join yours
        DropArea {
            id: drop
            parent: groupCard
            anchors.fill: parent
            onEntered: (drag) => drag.accept(Qt.CopyAction)
            onDropped: (d) => { if (d.hasUrls) { page.group = "mine"; page.addPaths(d.urls.map(u => u.toString())); d.accept(Qt.CopyAction) } }
        }
        Rectangle {
            parent: groupCard
            visible: drop.containsDrag
            anchors.fill: parent
            z: 5
            radius: page.c.radius
            color: page.c.mono ? "transparent" : Paint.alpha(page.c.accent, 0.06)
            border.width: 2; border.color: page.c.mono ? page.c.text : page.c.accent
        }
        // Which group: a row of them, or a menu where the row doesn't fit
        Item {
            width: parent.width
            height: groupSeg.visible ? groupSeg.height : groupMenu.height
            Segmented {
                id: groupSeg
                visible: implicitWidth <= parent.width
                fontSize: 12.5
                itemHeight: 28
                options: page.groupChoices
                current: page.showing
                onPicked: (v) => page.group = v
                Accessible.name: qsTr("Pictures")
            }
            Dropdown {
                id: groupMenu
                visible: !groupSeg.visible
                width: Math.min(parent.width, 280)
                menu: page.host ? page.host.menu : null
                options: page.groupChoices
                current: page.showing
                onPicked: (v) => page.group = v
                Accessible.name: qsTr("Pictures")
            }
        }
        Row {
            width: parent.width
            spacing: 10
            Text { id: groupTitle; visible: page.showing === "mine" && page.own.length > 0
                   text: page.own.length === 1 ? qsTr("1 picture") : qsTr("%1 pictures").arg(page.own.length)
                   color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text {
                width: parent.width - (groupTitle.visible ? groupTitle.width + 10 : 0)
                wrapMode: Text.Wrap
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                text: {
                    const redrawn = page.style !== ""
                    switch (page.showing) {
                    case "modern": return qsTr("Colour and light: Zirah’s Bloom, and pictures their makers shared on Unsplash. They work in every theme.")
                                          + (redrawn ? " " + qsTr("Here, redrawn in %1’s colours.").arg(page.theme) : "")
                    case "classic": return qsTr("Villages and the countryside: old watercolours from Birmingham Museums Trust, and photographs, shared on Unsplash. Cropped to fit the screen: About this picture shows the whole picture.")
                                           + (redrawn ? " " + qsTr("Here, redrawn in %1’s colours.").arg(page.theme) : "")
                    case "technology": return qsTr("Bridges, the night sky and science up close, as photographers and 3D artists shared them on Unsplash.")
                                              + (redrawn ? " " + qsTr("Here, redrawn in %1’s colours.").arg(page.theme) : "")
                    case "more": return qsTr("Pictures that were in Zirah before. Get one and it joins its group. Each comes from zirah.org only when you press Get, and is kept only if it’s exactly the file Zirah expects.")
                    case "mine": return qsTr("Add pictures, or drop them here. They’re copied into your wallpapers, so they keep working if you move the originals. In Files and on the desktop, right-click a picture › Set as Wallpaper.")
                    default: return qsTr("3D renders made for %1 and photographs (in the classic themes, redrawn in that theme’s colours), and the theme’s own pattern.").arg(page.theme)
                    }
                }
            }
        }
        // The theme's own, and its pattern
        Flow {
            visible: page.showing === "theme"
            width: parent.width
            spacing: 10
            Repeater {
                model: page.showing === "theme" ? page.pictures.map(p => ({ value: p.id, name: p.name })).concat([{ value: "pattern", name: qsTr("The theme’s pattern") }]) : []
                delegate: PictureTile { required property var modelData; value: modelData.value; name: modelData.name }
            }
        }
        // Modern, Classic, Technology
        Flow {
            visible: page.showingGroup !== null
            width: parent.width
            spacing: 10
            Repeater {
                model: page.showingGroup ? page.showingGroup.pictures.concat(page.more.filter((m) => m.have && m.group === page.showing)) : []
                delegate: PictureTile {
                    required property var modelData
                    value: modelData.dir ? MorePictures.path(modelData.id, page.style) : page.shown(modelData.id)
                    name: page.say(modelData.name)
                    // (Zirah's own beside NASA's say so, and every tile in a row is as tall)
                    sub: page.byline(modelData) || (page.showingGroup.pictures.some((x) => page.byline(x) !== "") ? qsTr("Made by Zirah") : "")
                    info: (modelData.whole || "") !== "" ? modelData : null
                }
            }
        }
        // Yours
        Item {
            visible: page.showing === "mine"
            width: parent.width
            height: visible ? ownFlow.height : 0
            Flow {
                id: ownFlow
                width: parent.width
                spacing: 10
                // A picture chosen from elsewhere before there was a collection
                PictureTile {
                    visible: page.chosen.startsWith("/") && !page.own.some(o => o.path === page.chosen)
                    value: page.chosen.startsWith("/") ? page.chosen : ""
                    name: qsTr("Current picture")
                }
                Repeater {
                    model: page.own
                    delegate: PictureTile { required property var modelData; value: modelData.path; name: modelData.name; removable: true }
                }
                PictureTile { adder: true; name: qsTr("Add pictures…") }
            }
        }
        // More pictures: the shelf
        Flow {
            visible: page.showing === "more"
            width: parent.width
            spacing: 10
            Repeater {
                model: page.showing === "more" ? page.more : []
                delegate: ShelfTile { required property var modelData; pic: modelData }
            }
        }
        Small {
            visible: page.showing === "more"
            width: parent.width
            text: qsTr("Zirah’s website learns which picture you get, and your internet address, as any website does. Nothing else is sent.")
        }
    }

    // ---- Change by itself ----------------------------------------------------------------
    Card {
        id: slideCard
        width: parent.width
        readonly property string interval: (Appearance.slideshow || {}).interval || ""
        readonly property string slideSource: (Appearance.slideshow || {}).source || "mine"
        // Through one group, yours, or Zirah's for the theme and yours
        readonly property var sources: page.groupChoices.filter((o) => o.value !== "more").concat([{ label: qsTr("Zirah’s and yours"), value: "all" }])
        // …as the sentence under the title says it: "Every day, from Modern"
        readonly property string sourceName: slideSource === "theme" ? qsTr("%1’s own pictures").arg(page.theme)
                                           : slideSource === "mine" ? qsTr("your pictures")
                                           : slideSource === "all" ? qsTr("Zirah’s pictures and yours")
                                           : (sources.find((o) => o.value === slideSource) || { label: "" }).label
        Item {
            width: parent.width; height: 64
            Rectangle {
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 36; height: 36; radius: page.c.square ? 0 : 9
                color: page.c.mono ? page.c.bg : page.hue.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2; color: page.hue.ink; path: "M4 12a8 8 0 0 1 13.7-5.6 M20 4v4h-4 M20 12a8 8 0 0 1-13.7 5.6 M4 20v-4h4" }
            }
            Column {
                x: 64; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 64 - slideSeg.width - 32
                spacing: 2
                Text { text: qsTr("Change the picture by itself"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Small {
                    width: parent.width
                    text: slideCard.interval === "hour" ? qsTr("Every hour, from %1").arg(slideCard.sourceName)
                        : slideCard.interval === "day" ? qsTr("Every day, from %1").arg(slideCard.sourceName)
                        : qsTr("Goes through the pictures in order, on the theme you’re using.")
                }
            }
            Segmented {
                id: slideSeg
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                options: [{ label: qsTr("Never"), value: "" }, { label: qsTr("Every hour"), value: "hour" }, { label: qsTr("Every day"), value: "day" }]
                current: slideCard.interval
                onPicked: (v) => ControlPanel.setSlideshow(v, slideCard.slideSource)
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
        }
        SettingRow {
            title: qsTr("Pictures to go through")
            dimmed: slideCard.interval === ""
            divider: false
            Dropdown {
                enabled: slideCard.interval !== ""
                width: 220
                menu: page.host ? page.host.menu : null
                options: slideCard.sources
                current: slideCard.slideSource
                onPicked: (v) => ControlPanel.setSlideshow(slideCard.interval, v)
                Accessible.name: qsTr("Pictures to go through")
            }
        }
    }

    Small {
        width: parent.width
        text: qsTr("Each theme keeps its own picture. Modern, Classic and Technology work in every theme (in the classic themes, redrawn in that theme’s colours), and so do your own pictures and those from More pictures.")
    }
}
