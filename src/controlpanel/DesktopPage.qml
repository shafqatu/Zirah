import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import Zirah.Pim
import "Paint.js" as Paint

// Control Panel › Desktop & Dock (the canvas board "Control Panel: Everyday"):
// one live picture of your desktop — your wallpaper, the dock with your apps
// where and how big you chose, the desktop's icons, and the hot corners
// glowing — with each corner's action picked right beside it. Under it, the
// dock and what the desktop shows. The shell keeps all of it (shell.json
// "prefs") and changes at once.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var prefs: Appearance.prefs
    readonly property string dock: Appearance.dockPosition || "bottom"
    readonly property var apps: ControlPanel.dockApps()
    readonly property var hue: Paint.hue("#6366F1", t, c)
    function pref(key, fallback) { const v = prefs[key]; return v === undefined ? fallback : v }
    function set(key, value) { const why = ControlPanel.setPref(key, value); if (why && host) host.toast(why) }
    // See-through (10 Dec 2026): how much of the wallpaper shows through the
    // top bar, the dock and the All apps grid, 0 solid to 100 clear. Unset
    // (-1) is the theme's own at the current effects level; Reduce
    // transparency (Accessibility) keeps all three solid.
    readonly property bool solidOnly: pref("a11y.solid", false) === true
    function ownSee(kind) {
        const fill = kind === "bar" ? t.barBg : kind === "dock" ? t.dockBg : t.popBg
        return Math.round((1 - Qt.color(fill).a) * 100)
    }
    function seeNow(kind) {
        if (solidOnly) return 0
        const v = pref("look." + kind, -1)
        return v < 0 ? ownSee(kind) : v
    }
    function panelFill(kind) {
        const solid = kind === "bar" ? t.barSolid : kind === "dock" ? t.dockSolid : t.popSolid   // "grid": the launcher's card
        return Paint.alpha(solid, 1 - seeNow(kind) / 100)
    }

    readonly property var cornerChoices: [
        { value: "none", label: qsTr("Nothing") }, { value: "windows", label: qsTr("All windows") },
        { value: "desktops", label: qsTr("All desktops") }, { value: "desktop", label: qsTr("Show the desktop") },
        { value: "apps", label: qsTr("Apps") }, { value: "lock", label: qsTr("Lock the screen") }]
    readonly property var deskItems: [
        { key: "desk.home", label: qsTr("Home"), sub: qsTr("Your home folder"), fx: "home", kind: "home", def: true },
        { key: "desk.trash", label: qsTr("Trash"), sub: qsTr("Drop files here, apps to uninstall"), fx: "trash", kind: "trash", def: true },
        { key: "desk.drives", label: qsTr("Drives"), sub: qsTr("USB sticks and disks, while plugged in"), fx: "", kind: "drive", def: false },
        { key: "desk.files", label: qsTr("Your files"), sub: qsTr("What’s in the Desktop folder"), fx: "documents", kind: "folder", def: true }]

    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: page.c.divider }
    component Label: Text { color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13) }
    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }

    // Each corner's action, beside it
    component Corner: Column {
        id: corner
        property string key
        property string fallback: "none"   // the shell's own default, before it has saved any
        property string where
        property bool rightSide
        property bool fixed: false
        spacing: 4
        width: stage.chipW
        Text {
            anchors.right: corner.rightSide ? undefined : parent.right
            text: corner.where
            color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
        }
        Dropdown {
            visible: !corner.fixed
            width: parent.width; fontSize: 12
            menu: page.host ? page.host.menu : null
            options: page.cornerChoices
            current: page.pref(corner.key, corner.fallback)
            onPicked: (v) => page.set(corner.key, v)
            Accessible.name: corner.where
        }
        Rectangle {
            visible: corner.fixed
            width: parent.width; height: 30
            radius: page.c.fieldRadius
            color: "transparent"
            border.width: 1; border.color: page.c.divider
            Text {
                anchors.verticalCenter: parent.verticalCenter; x: 10
                width: parent.width - 20; elide: Text.ElideRight   // (inside its box in a narrow window)
                text: qsTr("Power menu, always"); color: page.c.muted
                font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // ---- The picture -------------------------------------------------------
    PageHero {
        id: hero
        width: parent.width
        hue: "#6366F1"
        padding: 18
        Item {
            id: stage
            width: parent.width
            height: screen.height + 8
            readonly property int chipW: Math.min(200, Math.max(150, (width - screen.width) / 2 - 16))

            Rectangle {
                id: screen
                width: Math.min(360, stage.width - 2 * 172)
                height: Math.round(width * 0.62)
                anchors.horizontalCenter: parent.horizontalCenter
                y: 4
                radius: page.c.square ? 0 : 10
                color: page.c.mono ? page.c.text : page.t.bevel ? "#2A2D38" : "#1E293B"
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("Your desktop, as set below")

                Item {
                    id: shot
                    anchors.fill: parent
                    anchors.margins: page.c.mono ? 2 : page.c.square ? 3 : 5
                    clip: true
                    readonly property real k: width / 1440        // the desktop, scaled down

                    Wallpaper { anchors.fill: parent }
                    // The top bar
                    Rectangle { width: parent.width; height: 9; color: page.panelFill("bar"); Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.t.barBorder } }
                    // A window
                    Rectangle {
                        x: Math.round(parent.width * 0.1); y: Math.round(parent.height * 0.17)
                        width: Math.round(parent.width * 0.45); height: Math.round(parent.height * 0.5)
                        radius: page.c.square ? 0 : 4
                        color: page.t.cBg
                        border.width: page.c.mono || page.c.square ? 1 : 0; border.color: page.c.text
                        Rectangle { width: parent.width; height: 11; radius: parent.radius; color: page.t.toolBg }
                        Column {
                            x: 10; y: 20; spacing: 6
                            Repeater {
                                model: [0.55, 0.82, 0.74, 0.62]
                                delegate: Rectangle { required property real modelData; required property int index
                                                      width: (shot.width * 0.45 - 20) * modelData; height: index === 0 ? 6 : 4; radius: 2
                                                      color: page.c.mono ? page.c.text : index === 0 ? "#94A3B8" : "#E2E8F0" }
                            }
                        }
                    }
                    // The desktop's icons, top right (clear of a dock on the right)
                    Column {
                        anchors.right: parent.right
                        anchors.rightMargin: page.dock === (Say.rightToLeft ? "left" : "right") ? dockPlate.width + 12 : 6
                        y: 15
                        spacing: 2
                        Repeater {
                            model: page.deskItems.filter((d) => page.pref(d.key, d.def) && d.key !== "desk.files")
                            delegate: Column {
                                required property var modelData
                                spacing: 0
                                Item {
                                    width: 30; height: 24
                                    FileIcon { kind: modelData.kind; scale: 0.42; transformOrigin: Item.TopLeft }
                                }
                                Rectangle {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: lab.implicitWidth + 4; height: lab.implicitHeight
                                    radius: 2; color: page.c.mono ? page.c.bg : Qt.rgba(0, 0, 0, 0.45)
                                    Text { id: lab; anchors.centerIn: parent; text: modelData.label; font.pixelSize: 7; font.family: page.t.font
                                           color: page.c.mono ? page.c.text : "#FFFFFF" }
                                }
                            }
                        }
                    }
                    // The dock, where it sits and as big as chosen; the middle app
                    // grows under the pointer when magnifying is on
                    Rectangle {
                        id: dockPlate
                        readonly property bool vertical: page.dock !== "bottom"
                        readonly property int tile: Math.round((34 + Math.round(page.pref("dock.size", 50) * 0.24)) * shot.k * 1.6)
                        readonly property int magnified: page.pref("dock.magnify", true) && !Appearance.reduceMotion ? Math.round(page.apps.length / 2) : -1
                        width: vertical ? tile + 8 : strip.width + 10
                        height: vertical ? strip.height + 10 : tile + 8
                        // (the dock keeps its side when the desktop is turned round)
                        x: !vertical ? (parent.width - width) / 2 : (page.dock === "left") !== Say.rightToLeft ? 4 : parent.width - width - 4
                        y: vertical ? (parent.height - height) / 2 + 4 : parent.height - height - 4
                        radius: page.c.square ? 0 : 6
                        color: page.panelFill("dock")
                        border.width: 1; border.color: page.c.mono ? page.c.text : page.t.dockBorder
                        // "Always" hides it: shown faint, as it is until the pointer comes
                        opacity: page.pref("dock.hide", "big") === "always" ? 0.35 : 1
                        Grid {
                            id: strip
                            anchors.centerIn: parent
                            columns: dockPlate.vertical ? 1 : 32
                            spacing: 3
                            verticalItemAlignment: Grid.AlignBottom
                            Repeater {
                                model: page.apps
                                delegate: AppIcon {
                                    required property var modelData
                                    required property int index
                                    appId: modelData.id; icon: modelData.icon
                                    size: index === dockPlate.magnified ? Math.round(dockPlate.tile * 1.3) : dockPlate.tile
                                    radius: Math.max(2, Math.round(size * 0.22))
                                }
                            }
                        }
                    }
                    // The hot corners, glowing where one does something
                    Repeater {
                        model: [{ k: "tl", x: 0, y: 0 }, { k: "bl", x: 0, y: 1 }, { k: "br", x: 1, y: 1 }]
                        delegate: Item {
                            required property var modelData
                            readonly property bool lit: page.pref("corner." + modelData.k, modelData.k === "tl" ? "windows" : modelData.k === "br" ? "desktop" : "none") !== "none"
                            visible: lit
                            x: modelData.x ? shot.width - 34 : -34; y: modelData.y ? shot.height - 34 : -34
                            width: 68; height: 68
                            Repeater {
                                model: [1.0, 0.68, 0.4]
                                delegate: Rectangle {
                                    required property real modelData
                                    anchors.centerIn: parent
                                    width: 68 * modelData; height: width; radius: width / 2
                                    color: page.c.mono ? page.c.text : page.hue.mid
                                    opacity: page.c.mono ? (modelData < 0.5 ? 1 : 0) : 0.22
                                }
                            }
                        }
                    }
                }
            }

            Corner { key: "corner.tl"; fallback: "windows"; where: qsTr("Top left"); x: screen.x - 14 - width; y: screen.y }
            Corner { key: ""; where: qsTr("Top right"); rightSide: true; fixed: true; x: screen.x + screen.width + 14; y: screen.y }
            Corner { key: "corner.bl"; where: qsTr("Bottom left"); x: screen.x - 14 - width; y: screen.y + screen.height - height }
            Corner { key: "corner.br"; fallback: "desktop"; where: qsTr("Bottom right"); rightSide: true; x: screen.x + screen.width + 14; y: screen.y + screen.height - height }
        }
    }

    Row {
        width: parent.width
        spacing: 12

        // ---- The dock -----------------------------------------------------
        Card {
            width: Math.round((parent.width - 12) * 0.58)
            spacing: 0
            Item {
                x: 16; width: parent.width - 32; height: places.height + 26
                Label { text: qsTr("Dock"); font.weight: Font.DemiBold; anchors.verticalCenter: places.verticalCenter; anchors.verticalCenterOffset: -9 }
                Row {
                    id: places
                    property bool upright: true      // (the dock keeps its side in every language)
                    anchors.right: parent.right; y: 14
                    spacing: 12
                    Repeater {
                        model: [{ value: "left", label: qsTr("Left") }, { value: "bottom", label: qsTr("Bottom") }, { value: "right", label: qsTr("Right") }]
                        delegate: Column {
                            id: place
                            required property var modelData
                            readonly property bool on: page.dock === modelData.value
                            spacing: 5
                            Rectangle {
                                width: 84; height: 52
                                radius: page.c.square ? 0 : 6
                                color: page.hue.soft
                                border.width: place.on ? 2 : 1
                                border.color: place.on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.divider
                                Rectangle { x: 2; y: 2; width: parent.width - 4; height: 5; color: page.t.barSolid }
                                Rectangle {
                                    color: page.hue.mid
                                    radius: page.c.square ? 0 : 2
                                    width: place.modelData.value === "bottom" ? 36 : 5
                                    height: place.modelData.value === "bottom" ? 5 : 26
                                    x: place.modelData.value === "left" ? 4 : place.modelData.value === "right" ? parent.width - 9 : (parent.width - width) / 2
                                    y: place.modelData.value === "bottom" ? parent.height - 9 : (parent.height - height) / 2 + 3
                                }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: ControlPanel.setDockPosition(place.modelData.value) }
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: place.modelData.label
                                Accessible.checked: place.on
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: place.modelData.label
                                color: place.on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.text
                                font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: place.on ? Font.DemiBold : Font.Normal
                            }
                        }
                    }
                }
            }
            Line {}
            Item {
                x: 16; width: parent.width - 32; height: 46
                Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Size"); font.weight: Font.Medium }
                Row {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 12; height: 5; radius: 1; color: page.c.muted }
                    ValueSlider {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 180
                        from: 0; to: 100; step: 10
                        value: page.pref("dock.size", 50)
                        name: qsTr("Dock size")
                        onMoved: (v) => page.set("dock.size", Math.round(v))
                    }
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 20; height: 9; radius: 2; color: page.c.muted }
                }
            }
            Line {}
            SettingRow {
                title: qsTr("Magnify when the pointer passes")
                subtitle: Appearance.reduceMotion ? qsTr("Off while Reduce motion is on (Accessibility)") : qsTr("Off by itself with Reduce motion")
                dimmed: Appearance.reduceMotion
                Toggle {
                    name: qsTr("Magnify when the pointer passes")
                    enabled: !Appearance.reduceMotion
                    checked: page.pref("dock.magnify", true) && !Appearance.reduceMotion
                    onToggled: (on) => page.set("dock.magnify", on)
                }
            }
            SettingRow {
                title: qsTr("Hide the dock")
                subtitle: qsTr("It comes back when the pointer touches that edge")
                Segmented {
                    itemHeight: 26
                    options: [{ value: "never", label: qsTr("Never") }, { value: "big", label: qsTr("For big windows") }, { value: "always", label: qsTr("Always") }]
                    current: page.pref("dock.hide", "big")
                    onPicked: (v) => page.set("dock.hide", v)
                }
            }
            SettingRow {
                title: qsTr("Show apps that are open but not kept in it")
                subtitle: qsTr("With a dot under each")
                divider: false
                Toggle { name: qsTr("Show apps that are open but not kept in the dock"); checked: page.pref("dock.running", true); onToggled: (on) => page.set("dock.running", on) }
            }
        }

        // ---- On the desktop -----------------------------------------------
        Card {
            width: parent.width - 12 - Math.round((parent.width - 12) * 0.58)
            padding: 14
            spacing: 10
            Label { text: qsTr("On the desktop"); font.weight: Font.DemiBold }
            Grid {
                width: parent.width
                columns: 2
                spacing: 10
                Repeater {
                    model: page.deskItems
                    delegate: Rectangle {
                        id: tile
                        required property var modelData
                        readonly property bool on: page.pref(modelData.key, modelData.def) === true
                        width: (parent.width - 10) / 2; height: 112
                        radius: page.c.itemRadius
                        color: on ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, 0.07)) : page.c.bg
                        border.width: on ? 2 : 1
                        border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.divider
                        Column {
                            anchors.centerIn: parent
                            width: parent.width - 16
                            spacing: 3
                            Item {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 38; height: 38
                                opacity: tile.on ? 1 : 0.45
                                FxIcon { id: fx; anchors.fill: parent; size: 38; iconId: tile.modelData.fx; visible: tile.modelData.fx !== "" && available }
                                Item {
                                    visible: !fx.visible
                                    anchors.fill: parent
                                    FileIcon { kind: tile.modelData.kind; scale: 0.56; transformOrigin: Item.TopLeft; y: 3 }
                                }
                            }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; width: Math.min(implicitWidth, parent.width); elide: Text.ElideRight   // (cut short in a narrow tile)
                                   text: tile.modelData.label; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: tile.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                        // The tick
                        Rectangle {
                            x: parent.width - 24; y: 7
                            width: 17; height: 17; radius: page.c.square ? 0 : 9
                            color: tile.on ? (page.c.mono ? page.c.text : page.c.accent) : "transparent"
                            border.width: tile.on ? 0 : 1.5; border.color: page.c.muted
                            Text { anchors.centerIn: parent; visible: tile.on; text: "✓"; color: page.c.mono ? page.c.bg : "#FFFFFF"; font.pixelSize: 11; font.bold: true }
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.set(tile.modelData.key, !tile.on) }
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: modelData.label
                        Accessible.checked: on
                    }
                }
            }
            Small { width: parent.width; text: qsTr("Drives show up once they’re plugged in and let in (Security Center › USB).") }
        }
    }

    // ---- See-through: the top bar, the dock and the All apps grid ------------
    Card {
        id: seeCard
        width: parent.width
        padding: 14
        spacing: 10
        Row {
            spacing: 10
            Label { id: seeTitle; text: qsTr("See-through"); font.weight: Font.DemiBold }
            Text {
                anchors.baseline: seeTitle.baseline
                text: page.solidOnly ? qsTr("Solid while Reduce transparency is on (Accessibility)") : qsTr("How much of the wallpaper shows through")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Row {
            id: seeRow
            width: parent.width
            spacing: 12
            Repeater {
                model: [{ kind: "bar", label: qsTr("Top bar") }, { kind: "dock", label: qsTr("Dock") }, { kind: "grid", label: qsTr("All apps") }]
                delegate: Column {
                    id: see
                    required property var modelData
                    readonly property string kind: modelData.kind
                    readonly property int value: page.seeNow(kind)
                    readonly property bool own: page.pref("look." + kind, -1) < 0
                    readonly property color fill: page.panelFill(kind)
                    width: (seeRow.width - 24) / 3
                    spacing: 8
                    // The panel over your wallpaper, as see-through as set
                    Rectangle {
                        width: parent.width; height: 92
                        radius: page.c.square ? 0 : 8
                        clip: true
                        color: page.c.mono ? page.c.text : "#1E293B"
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        Item {
                            anchors.fill: parent; anchors.margins: page.c.mono ? 1 : 0
                            clip: true
                            Wallpaper { anchors.fill: parent }
                            // Top bar: a strip with a menu, the clock and the power button
                            Rectangle {
                                visible: see.kind === "bar"
                                width: parent.width; height: 22
                                color: see.fill
                                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.t.barBorder }
                                Rectangle { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: page.c.square ? 0 : 3; color: page.c.mono ? page.t.barText : page.c.accent }
                                Rectangle { x: 24; anchors.verticalCenter: parent.verticalCenter; width: 38; height: 4; radius: 2; color: page.t.barText; opacity: 0.7 }
                                Text { anchors.right: parent.right; anchors.rightMargin: 22; anchors.verticalCenter: parent.verticalCenter
                                       text: "11:39"; color: page.t.barText; font.family: page.t.font; font.pixelSize: 9; font.weight: Font.DemiBold }
                                Rectangle { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4
                                            color: "transparent"; border.width: 1.5; border.color: page.t.barText }
                            }
                            // Dock: a plate with a few tiles
                            Rectangle {
                                visible: see.kind === "dock"
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                                width: 6 * 20 + 10; height: 28
                                radius: page.c.square ? 0 : 7
                                color: see.fill
                                border.width: 1; border.color: page.c.mono ? page.c.text : page.t.dockBorder
                                Row {
                                    anchors.centerIn: parent
                                    spacing: 4
                                    Repeater {
                                        model: ["#3B82F6", "#F97316", "#0EA5E9", "#F59E0B", "#7C3AED", "#2563EB"]
                                        delegate: Rectangle { required property string modelData; width: 16; height: 16; radius: page.c.square ? 0 : 4
                                                              color: page.c.mono ? page.c.bg : modelData; border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
                                    }
                                }
                            }
                            // All apps: the card under the top bar, with its search and grid
                            Rectangle {
                                visible: see.kind === "grid"
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 8
                                width: Math.min(parent.width - 30, 150); height: parent.height - 16
                                radius: page.c.square ? 0 : 7
                                color: see.fill
                                border.width: 1; border.color: page.c.mono ? page.c.text : page.t.popBorder
                                Rectangle { x: 8; y: 7; width: parent.width - 16; height: 11; radius: page.c.square ? 0 : 3
                                            color: Paint.alpha(page.t.fieldBg, Math.max(0.35, 1 - see.value / 100)); border.width: 1; border.color: page.t.fieldBorder }
                                Grid {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    y: 25
                                    columns: 5; spacing: 7
                                    Repeater {
                                        model: ["#3B82F6", "#F97316", "#0EA5E9", "#F59E0B", "#7C3AED", "#16A34A", "#DB2777", "#64748B", "#0D9488", "#2563EB"]
                                        delegate: Rectangle { required property string modelData; width: 16; height: 16; radius: page.c.square ? 0 : 4
                                                              color: page.c.mono ? page.c.bg : modelData; border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
                                    }
                                }
                            }
                        }
                    }
                    Item {
                        width: parent.width; height: seeName.implicitHeight
                        Text { id: seeName; text: see.modelData.label; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text {
                            anchors.right: parent.right; anchors.baseline: seeName.baseline
                            text: page.solidOnly ? qsTr("Solid") : see.value === 0 ? qsTr("Solid") : qsTr("%1% clear").arg(see.value)
                            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                    ValueSlider {
                        width: parent.width
                        from: 0; to: 100; step: 5
                        enabled: !page.solidOnly
                        value: see.value
                        name: qsTr("How see-through the %1 is").arg(see.modelData.label)
                        onMoved: (v) => page.set("look." + see.kind, Math.round(v))
                    }
                    Item {
                        width: parent.width; height: 18
                        Text { text: qsTr("Solid"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; visible: !see.own && !page.solidOnly
                               text: qsTr("Theme’s own"); color: page.c.mono ? page.c.text : page.c.accent; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.underline: true
                               MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: page.set("look." + see.kind, -1) }
                               Accessible.role: Accessible.Button; Accessible.name: qsTr("Back to the theme’s own for the %1").arg(see.modelData.label) }
                        Text { anchors.right: parent.right; text: qsTr("Clear"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
            }
        }
    }

    // ---- The top bar: the next event (Calendar; the design's board "Top bar") ----
    Card {
        id: nextCard
        width: parent.width
        padding: 14
        spacing: 6
        property int minutes: 15
        function load() { Pim.ask("settings", {}, (r) => { if (r && r.pill !== undefined) nextCard.minutes = r.pill }) }
        Component.onCompleted: load()
        Connections { target: Pim; function onChanged(what) { if (what === "connected" || what === "today") nextCard.load() } }
        Label { text: qsTr("Top bar"); font.weight: Font.DemiBold }
        SettingRow {
            title: qsTr("Next event")
            subtitle: qsTr("A small pill with your next event from Calendar, before it starts and while it lasts, then gone. It never shows titles while the screen is shared.")
            divider: false
            Segmented {
                itemHeight: 26
                options: [{ value: 0, label: qsTr("Off") }, { value: 15, label: qsTr("15 minutes before") }, { value: 60, label: qsTr("1 hour before") }]
                current: nextCard.minutes
                onPicked: (v) => { nextCard.minutes = v; Pim.ask("setSetting", { key: "pill.minutes", value: String(v) }) }
            }
        }
        // Zirah Weather (src/weather, the shell's weather.h): beside the clock once a place is picked
        SettingRow {
            title: qsTr("Weather")
            subtitle: qsTr("A small picture and the temperature beside the clock, once you’ve picked a place in Zirah Weather; a dot when a warning covers it.")
            divider: false
            Toggle { name: qsTr("Show the weather in the top bar"); checked: page.pref("bar.weather", true); onToggled: (on) => page.set("bar.weather", on) }
        }
    }
}
