import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Fonts: the two typefaces Zirah uses, set as specimens
// (the interface's and the monospaced one), the text size shown at each
// step; the theme's type or your own; then the fonts on this computer, each
// in its own face, and installing more by dropping files on the page.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#F59E0B"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property bool ownFonts: Appearance.uiFont !== "" || Appearance.monoFont !== ""
    property string filter: ""
    property var found: []        // font files lying in Downloads and the like
    readonly property var shown: {
        const f = filter.trim().toLowerCase()
        return f ? Fonts.families.filter(x => x.name.toLowerCase().indexOf(f) >= 0) : Fonts.families
    }
    readonly property int yours: Fonts.families.filter((x) => x.user).length

    Connections {
        target: Fonts
        function onInstalled(message) { if (page.host) page.host.toast(message); page.found = Fonts.findFontFiles() }
    }
    Component.onCompleted: found = Fonts.findFontFiles()

    function pick(mono) {
        const names = Fonts.names(mono)
        page.host.picker.open(mono ? qsTr("Monospaced font") : qsTr("Interface font"),
                              names.map(n => ({ value: n, label: n })),
                              mono ? page.t.monoFont : page.t.font,
                              (v) => mono ? ControlPanel.setFonts(Appearance.uiFont || page.t.themeFont, v)
                                          : ControlPanel.setFonts(v, Appearance.monoFont || page.t.themeMonoFont),
                              true)
    }

    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Tile: Rectangle {
        radius: page.c.itemRadius
        color: page.c.mono ? page.c.bg : page.c.card
        border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
    }
    component Pill: Rectangle {
        property string text
        property bool strong: false
        width: pillText.implicitWidth + 16; height: 20; radius: page.c.square ? 0 : 10
        color: page.c.mono ? (strong ? page.c.text : page.c.bg) : strong ? Paint.alpha(page.c.accent, page.t.dark ? 0.24 : 0.12) : Paint.alpha(page.c.text, 0.06)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Text { id: pillText; anchors.centerIn: parent; text: parent.text
               color: page.c.mono ? (parent.strong ? page.c.bg : page.c.text) : parent.strong ? page.c.accent : page.c.muted
               font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
    }

    // ---- The two typefaces, as specimens ----------------------------------------------
    PageHero {
        width: parent.width
        hue: page.hueColor
        padding: 16
        Column {
            width: parent.width
            spacing: 14
            Row {
                width: parent.width
                spacing: 12
                // The interface's type
                Tile {
                    id: uiSpecimen
                    width: Math.round((parent.width - 12) * 0.55); height: 176
                    clip: true
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("Interface font: %1").arg(page.t.font)
                    Text { x: 16; y: 12; text: qsTr("INTERFACE"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text {
                        x: 14; y: 26
                        text: "Aa"; color: page.c.text
                        font.family: page.t.font; font.pixelSize: 68; font.weight: Font.DemiBold
                    }
                    Column {
                        x: 132; y: 34
                        width: parent.width - 132 - 14
                        spacing: 3
                        Text { width: parent.width; elide: Text.ElideRight; text: page.t.font; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight
                               text: Appearance.uiFont !== "" ? qsTr("Your choice") : qsTr("%1’s own").arg(Appearance.theme)
                               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        Text { width: parent.width; topPadding: 6; elide: Text.ElideRight; text: "Regular  Medium  Bold"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    Rectangle { x: 16; y: 112; width: parent.width - 32; height: 1; color: page.c.divider }
                    Column {
                        x: 16; y: 122
                        width: parent.width - 32
                        spacing: 4
                        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Sphinx of black quartz, judge my vow."); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14) }
                        Text { width: parent.width; elide: Text.ElideRight; text: "ABCDEFGHIJKLMNOPQRSTUVWXYZ  0123456789"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.letterSpacing: 0.5 }
                    }
                }
                // The monospaced one
                Rectangle {
                    width: parent.width - uiSpecimen.width - 12; height: 176
                    radius: page.c.itemRadius
                    clip: true
                    color: page.c.mono ? page.c.text : page.t.bevel ? "#2A2D38" : "#1E293B"
                    border.width: page.c.mono ? 0 : 1; border.color: Paint.alpha("#000000", 0.2)
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("Monospaced font: %1").arg(page.t.monoFont)
                    readonly property color ink: page.c.mono ? page.c.bg : "#E2E8F0"
                    readonly property color dim: page.c.mono ? page.c.bg : "#94A3B8"
                    readonly property color lit: page.c.mono ? page.c.bg : "#FCD34D"
                    Text { x: 16; y: 12; text: qsTr("MONOSPACE"); color: parent.lit; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Column {
                        x: 16; y: 34
                        width: parent.width - 32
                        spacing: 2
                        Text { width: parent.width; elide: Text.ElideRight; text: page.t.monoFont; color: parent.parent.ink; font.family: page.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: Appearance.monoFont !== "" ? qsTr("Your choice") : qsTr("%1’s own").arg(Appearance.theme)
                               color: parent.parent.dim; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    Column {
                        x: 16; y: 84
                        width: parent.width - 32
                        spacing: 3
                        Text { width: parent.width; elide: Text.ElideRight; text: "$ ls ~/Documents"; color: parent.parent.lit; font.family: page.t.monoFont; font.pixelSize: Theme.fs(13) }
                        Text { width: parent.width; elide: Text.ElideRight; text: "notes.md  plan.txt"; color: parent.parent.ink; font.family: page.t.monoFont; font.pixelSize: Theme.fs(13) }
                        Text { width: parent.width; elide: Text.ElideRight; text: "0O 1lI {} [] -> =>"; color: parent.parent.dim; font.family: page.t.monoFont; font.pixelSize: Theme.fs(13) }
                    }
                }
            }
            // The text size, shown at each step
            Item {
                width: parent.width; height: sizes.height
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - sizes.width - 16
                    spacing: 2
                    Text { text: qsTr("Text size"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Small { width: parent.width; text: qsTr("Everywhere in Zirah: the desktop and its apps.") }
                }
                Row {
                    id: sizes
                    anchors.right: parent.right
                    spacing: 8
                    // (tiles as wide as the longest name at the smallest letters, Hungarian's
                    // "Alapértelmezett", when the page has room for it)
                    FontMetrics { id: sizeWords; font.family: page.t.font; font.pixelSize: Theme.fs(8.5); font.weight: Font.DemiBold }
                    readonly property real tileW: Math.max(84, Math.min(Math.floor((parent.width * 0.62 - 3 * 8) / 4),
                        Math.ceil(Math.max(sizeWords.advanceWidth(qsTr("Small")), sizeWords.advanceWidth(qsTr("Default")),
                                           sizeWords.advanceWidth(qsTr("Large")), sizeWords.advanceWidth(qsTr("Larger")))) + 14))
                    Accessible.role: Accessible.Grouping
                    Accessible.name: qsTr("Text size")
                    Repeater {
                        model: [{ v: "Small", label: qsTr("Small"), px: 13 }, { v: "Default", label: qsTr("Default"), px: 16 },
                                { v: "Large", label: qsTr("Large"), px: 20 }, { v: "Larger", label: qsTr("Larger"), px: 25 }]
                        delegate: Rectangle {
                            id: size
                            required property var modelData
                            readonly property bool on: (Appearance.textSize || "Default") === modelData.v
                            width: sizes.tileW; height: 62
                            radius: page.c.itemRadius
                            color: on ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, page.t.dark ? 0.16 : 0.08)) : (page.c.mono ? page.c.bg : page.c.card)
                            border.width: on ? 2 : 1
                            border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.cardBorder
                            Text { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 23; text: "Aa"
                                   color: size.on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.text; font.family: page.t.font; font.pixelSize: size.modelData.px; font.weight: Font.DemiBold }
                            // (smaller letters for a name wider than the tile, Hungarian's "Alapértelmezett")
                            Text { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 7; text: size.modelData.label
                                   width: Math.min(implicitWidth, parent.width - 8); horizontalAlignment: Text.AlignHCenter
                                   fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.round(Theme.fs(8.5)); elide: Text.ElideRight
                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: size.on ? Font.DemiBold : Font.Normal }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: ControlPanel.setTextSize(size.modelData.v) }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.label
                            Accessible.checked: on
                        }
                    }
                }
            }
        }
    }

    // ---- The theme's type or yours ------------------------------------------------------
    Card {
        width: parent.width
        SettingRow {
            title: qsTr("Use the theme's fonts")
            subtitle: qsTr("Each theme has its own type. Turn this off to choose your own.")
            Toggle {
                name: qsTr("Use the theme's fonts")
                checked: !page.ownFonts
                onToggled: (on) => on ? ControlPanel.setFonts("", "") : ControlPanel.setFonts(page.t.themeFont, page.t.themeMonoFont)
            }
        }
        SettingRow {
            title: qsTr("Interface")
            subtitle: qsTr("Menus, windows and the desktop.")
            dimmed: !page.ownFonts
            Dropdown {
                width: 240
                enabled: page.ownFonts
                text: page.ownFonts ? page.t.font : qsTr("%1 (from %2)").arg(page.t.themeFont).arg(Appearance.theme)
                onClicked: page.pick(false)
            }
        }
        SettingRow {
            title: qsTr("Monospace")
            subtitle: qsTr("Terminal, Notes' monospaced mode and code.")
            dimmed: !page.ownFonts
            divider: false
            Dropdown {
                width: 240
                enabled: page.ownFonts
                text: page.ownFonts ? page.t.monoFont : qsTr("%1 (from %2)").arg(page.t.themeMonoFont).arg(Appearance.theme)
                onClicked: page.pick(true)
            }
        }
    }

    // ---- On this computer ------------------------------------------------------------------
    Card {
        id: installed
        width: parent.width
        Item {
            width: parent.width; height: 58
            Column {
                x: 16; anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    text: qsTr("Installed fonts")
                    color: page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Text {
                    text: (Fonts.families.length === 1 ? qsTr("1 family") : qsTr("%1 families").arg(Fonts.families.length))
                          + " · " + (page.yours === 0 ? qsTr("none added by you yet") : page.yours === 1 ? qsTr("1 added by you") : qsTr("%1 added by you").arg(page.yours))
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Field {
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                width: 200
                placeholder: qsTr("Search fonts")
                onEdited: page.filter = text
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
        }
        Text {
            visible: page.shown.length === 0
            x: 16; width: parent.width - 32; topPadding: 14; bottomPadding: 14
            wrapMode: Text.Wrap
            text: qsTr("No font called that.")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Repeater {
            model: page.shown
            delegate: Rectangle {
                id: fontRow
                required property var modelData
                required property int index
                width: installed.width
                height: 54
                color: rowMouse.containsMouse ? Paint.alpha(page.c.text, 0.03) : "transparent"
                readonly property string use: modelData.name === page.t.font ? qsTr("Interface")
                                              : (modelData.name === page.t.monoFont ? qsTr("Monospace") : "")
                MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
                // The face's initial, in itself
                Rectangle {
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    width: 34; height: 34; radius: page.c.itemRadius
                    color: page.c.mono ? page.c.bg : fontRow.use !== "" ? page.hue.soft : Paint.alpha(page.c.text, 0.05)
                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                    Text { anchors.centerIn: parent; text: "Ag"; color: fontRow.use !== "" ? page.hue.ink : page.c.text; font.family: fontRow.modelData.name; font.pixelSize: 16 }
                }
                Column {
                    x: 62; anchors.verticalCenter: parent.verticalCenter
                    width: 170
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: fontRow.modelData.name
                        color: page.c.text
                        font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: (fontRow.modelData.styles === 1 ? qsTr("1 style") : qsTr("%1 styles").arg(fontRow.modelData.styles)) + " · " + (fontRow.modelData.user ? qsTr("added by you") : qsTr("Zirah"))
                        color: page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Text {
                    x: 246; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 16 - (usePill.visible ? usePill.width : removeButton.visible ? removeButton.width : 0) - 14
                    elide: Text.ElideRight
                    text: qsTr("Sphinx of black quartz, judge my vow 0123")
                    color: page.c.text
                    font.family: fontRow.modelData.name; font.pixelSize: Theme.fs(17)
                }
                Pill {
                    id: usePill
                    visible: fontRow.use !== ""
                    strong: true
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    text: fontRow.use
                }
                PushButton {
                    id: removeButton
                    visible: fontRow.modelData.user && fontRow.use === ""
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    implicitHeight: 26; fontSize: 12
                    text: qsTr("Remove")
                    onClicked: page.host.confirm.ask(qsTr("Remove %1?").arg(fontRow.modelData.name),
                                                     qsTr("Apps that use it switch to another font."), qsTr("Remove"),
                                                     () => { const why = Fonts.remove(fontRow.modelData.name); if (why) page.host.toast(why) })
                }
                Rectangle { anchors.bottom: parent.bottom; x: 16; width: parent.width - 32; height: 1; color: page.c.divider; opacity: 0.7 }
            }
        }

        // Install: drop files here, or pick ones lying in Downloads
        Item {
            width: parent.width
            height: drop.height + 32
            Rectangle {
                id: drop
                x: 16; y: 16
                width: parent.width - 32
                height: dropColumn.implicitHeight + 32
                radius: page.c.radius
                color: dropArea.containsDrag ? (page.c.mono ? page.c.hover : Paint.alpha(page.c.accent, 0.07)) : (page.c.mono ? page.c.bg : page.hue.wash)
                border.width: 2
                border.color: dropArea.containsDrag ? (page.c.mono ? page.c.text : page.c.accent) : page.c.mono ? page.c.text : page.hue.line
                Row {
                    x: 18; anchors.verticalCenter: parent.verticalCenter
                    spacing: 14
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 44; height: 44; radius: page.c.square ? 0 : 22
                        color: page.c.mono ? page.c.bg : page.hue.soft
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        PathIcon {
                            anchors.centerIn: parent
                            size: 22; lineWidth: 2
                            path: "M12 4v11 M7 10l5 5l5-5 M5 20h14"
                            color: page.hue.ink
                        }
                    }
                    Column {
                        id: dropColumn
                        width: drop.width - 94
                        spacing: 3
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: Fonts.busy ? qsTr("Installing…") : qsTr("Drop .ttf, .otf or .woff2 files here")
                            color: page.c.text
                            font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: qsTr("They install for you, in %1. Fonts are checked first: damaged or disguised files are refused.").arg(Fonts.userFolder.replace(/^\/home\/[^/]+/, "~"))
                            color: page.c.muted
                            font.family: page.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                DropArea {
                    id: dropArea
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onDropped: (d) => { if (d.hasUrls) { d.accept(Qt.CopyAction); Fonts.install(d.urls) } }
                }
            }
        }
        Column {
            visible: page.found.length > 0
            width: parent.width
            Text {
                x: 16; bottomPadding: 6
                text: qsTr("Font files in your folders")
                color: page.c.text
                font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Repeater {
                model: page.found
                delegate: SettingRow {
                    required property var modelData
                    title: modelData.name
                    subtitle: modelData.folder
                    PushButton {
                        implicitHeight: 26; fontSize: 12
                        text: qsTr("Install")
                        enabled: !Fonts.busy
                        onClicked: Fonts.install([modelData.path])
                    }
                }
            }
            Item { width: 1; height: 8 }
        }
    }
}
