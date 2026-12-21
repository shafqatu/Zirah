import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Wallpaper: the picture behind your windows, large, on a
// screen with the theme's top bar and dock; beside it every theme with the
// picture it shows (each theme keeps its own). Then Zirah's pictures for the
// theme, the theme's own pattern, your pictures (drop them here), and
// changing the picture by itself.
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
        if (v === "") return Theme.defaultWallpaper(th) || "pattern"
        return v
    }
    readonly property string chosen: chosenFor(theme)
    function source(v) {
        if (!v || v === "pattern") return ""
        return v.startsWith("/") ? "file://" + v : "file:///usr/share/zirah/wallpapers/" + v + ".webp"
    }
    function nameOf(th, v) {
        if (v === "pattern") return qsTr("%1’s own pattern").arg(th)
        if (v.startsWith("/")) { const own = page.own.find((o) => o.path === v); return own ? own.name : v.split("/").pop() }
        const p = (Theme.wallpapers[th] || []).find((x) => x.id === v)
        return p ? p.name : v
    }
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
        // Remove one of yours (it goes to the Trash)
        Rectangle {
            visible: option.removable && (mouse.containsMouse || removeMouse.containsMouse)
            x: parent.width - width - 12; y: 12
            width: 26; height: 26; radius: page.c.square ? 0 : 13
            color: page.c.mono ? page.c.bg : page.t.dark ? "#26262A" : "#FFFFFF"
            border.width: 1; border.color: page.c.cardBorder
            PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.4; path: "M6 6l12 12 M18 6L6 18"; color: page.c.text }
            MouseArea { id: removeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: page.removeOwn(option.value, option.name) }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Remove %1").arg(option.name)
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

    // ---- Zirah's pictures -----------------------------------------------------------
    Card {
        width: parent.width
        padding: 16
        spacing: 12
        Column {
            width: parent.width
            spacing: 2
            Text { text: qsTr("Zirah’s pictures for %1").arg(page.theme); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                   Accessible.role: Accessible.Heading; Accessible.name: text }
            Small { width: parent.width; text: qsTr("3D renders made for it and photographs (in the classic themes, redrawn in that theme’s colours), and the theme’s own pattern.") }
        }
        Flow {
            width: parent.width
            spacing: 10
            Repeater {
                model: page.pictures.map(p => ({ value: p.id, name: p.name })).concat([{ value: "pattern", name: qsTr("The theme’s pattern") }])
                delegate: PictureTile { required property var modelData; value: modelData.value; name: modelData.name }
            }
        }
    }

    // ---- Yours -------------------------------------------------------------------------
    Card {
        width: parent.width
        padding: 16
        spacing: 12
        Column {
            width: parent.width
            spacing: 2
            Row {
                spacing: 10
                Text { id: yoursTitle; text: qsTr("Your pictures"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                       Accessible.role: Accessible.Heading; Accessible.name: text }
                Text { anchors.baseline: yoursTitle.baseline; visible: page.own.length > 0; text: page.own.length === 1 ? qsTr("1 picture") : qsTr("%1 pictures").arg(page.own.length)
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            Small {
                width: parent.width
                text: qsTr("Add pictures, or drop them here. They’re copied into your wallpapers, so they keep working if you move the originals. In Files and on the desktop, right-click a picture › Set as Wallpaper.")
            }
        }
        Item {
            width: parent.width
            height: ownFlow.height
            // Pictures dropped here (from Files or the desktop) join your wallpapers
            DropArea {
                id: drop
                anchors.fill: parent; anchors.margins: -8
                onEntered: (drag) => drag.accept(Qt.CopyAction)
                onDropped: (d) => { if (d.hasUrls) { page.addPaths(d.urls.map(u => u.toString())); d.accept(Qt.CopyAction) } }
            }
            Rectangle {
                visible: drop.containsDrag
                anchors.fill: parent; anchors.margins: -8
                radius: page.c.radius
                color: page.c.mono ? "transparent" : Paint.alpha(page.c.accent, 0.06)
                border.width: 2; border.color: page.c.mono ? page.c.text : page.c.accent
            }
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
    }

    // ---- Change by itself ----------------------------------------------------------------
    Card {
        id: slideCard
        width: parent.width
        readonly property string interval: (Appearance.slideshow || {}).interval || ""
        readonly property string slideSource: (Appearance.slideshow || {}).source || "mine"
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
                Small { width: parent.width; text: qsTr("Goes through the pictures in order, on the theme you’re using.") }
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
            Segmented {
                enabled: slideCard.interval !== ""
                options: [{ label: qsTr("Your pictures"), value: "mine" }, { label: qsTr("Zirah’s and yours"), value: "all" }]
                current: slideCard.slideSource
                onPicked: (v) => ControlPanel.setSlideshow(slideCard.interval, v)
            }
        }
    }

    Small {
        width: parent.width
        text: qsTr("Every theme has its own pictures: 3D renders made for it and photographs (in the classic themes, redrawn in that theme’s colours). The theme’s pattern and your own pictures work in any theme.")
    }
}
