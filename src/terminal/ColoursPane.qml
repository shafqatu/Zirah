import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Terminal
import "Looks.js" as Looks

// Terminal's Looks › Colours, in the Looks sheet and in Settings › Looks:
// Match the desktop, then Zirah's seven dark and seven light schemes as cards
// that show each one's real colours on a line of real output, then yours
// (made here, taken from the wallpaper, imported from another terminal's
// file). Pointing at a card tries it on the page (tried), a click or Enter
// keeps it. With "light by day, dark at night" on, a light card picks the
// day's scheme and a dark one the night's, as the Colours sheet did.
// The width comes from outside; implicitHeight is the content's (the sheet
// or the Settings page scrolls it).
Item {
    id: pane
    property string themeName: ""
    property var baseLook: null           // the desktop theme's look (Looks.look), for Match the desktop
    property string wallpaper: ""         // the desktop's picture (a path), for "From the wallpaper"
    signal tried(var name)                // a scheme's name ("" the desktop's), or undefined when the pointer leaves
    signal editScheme(var scheme)         // open the editor: a copy, with isNew for a new one

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool square: t.appRadius === 0
    readonly property bool mono: t.style === "mono"
    readonly property var dark: Looks.SCHEMES.filter(s => s.kind === "dark")
    readonly property var light: Looks.SCHEMES.filter(s => s.kind === "light")
    readonly property var own: TerminalApp.ownSchemes
    readonly property string inUse: TerminalApp.pairOn ? (Theme.night ? TerminalApp.nightScheme : TerminalApp.dayScheme) : TerminalApp.scheme
    readonly property int gap: 7
    readonly property int columns: Math.max(3, Math.floor((width + gap) / (84 + gap)))
    readonly property real cardW: Math.floor((width - (columns - 1) * gap) / columns)
    readonly property color accSoft: mono ? "transparent" : alpha(c.accent, t.dark ? 0.16 : 0.1)
    readonly property color warnInk: mono ? c.text : (t.dark ? "#FBBF24" : "#B45309")
    property string message: ""           // why an import or the wallpaper didn't work
    property string waiting: ""           // the file picker this pane asked for
    implicitWidth: 376
    implicitHeight: col.implicitHeight
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Colours")

    function alpha(col, a) { const q = Qt.color(String(col)); return Qt.rgba(q.r, q.g, q.b, a) }
    // "#AARRGGBB" laid on a background, as "#RRGGBB" (the schemes keep plain colours)
    function solid(col, over) {
        const a = Qt.color(String(col || over)), b = Qt.color(String(over))
        const h = (v) => ("0" + Math.round(Math.max(0, Math.min(1, v)) * 255).toString(16)).slice(-2)
        const m = (x, y) => x * a.a + y * (1 - a.a)
        return ("#" + h(m(a.r, b.r)) + h(m(a.g, b.g)) + h(m(a.b, b.b))).toUpperCase()
    }
    function darkPage(bg) { return SchemeTools.contrast(bg, "#FFFFFF") >= SchemeTools.contrast(bg, "#000000") }

    function pick(name, kind) {
        message = ""
        if (TerminalApp.pairOn) {
            if (kind === "light") TerminalApp.dayScheme = name
            else TerminalApp.nightScheme = name
            tried(undefined)          // show what the desktop's light or dark picks now
        } else {
            TerminalApp.scheme = name
        }
    }
    function matchDesktop() { message = ""; TerminalApp.pairOn = false; TerminalApp.scheme = "" }
    function togglePair() {
        const on = !TerminalApp.pairOn
        if (on) {
            // The scheme in use becomes its half of the pair
            const cur = Looks.scheme(TerminalApp.scheme, own)
            if (cur && cur.kind === "dark") TerminalApp.nightScheme = cur.name
            if (cur && cur.kind === "light") TerminalApp.dayScheme = cur.name
        }
        TerminalApp.pairOn = on
    }

    // A name no scheme has yet: Zirah's are never shadowed, yours are replaced
    function freeName(base) {
        base = (base || qsTr("My colours")).replace(/\s+/g, " ").trim().slice(0, 34)
        const taken = (n) => Looks.SCHEMES.some(s => s.name === n) || own.some(s => s.name === n)
        if (!taken(base)) return base
        for (let n = 2; n < 100; ++n) if (!taken(base + " " + n)) return base + " " + n
        return base
    }
    // New…: the editor starts from the scheme in use (or the desktop's colours)
    function newScheme() {
        message = ""
        const cur = Looks.scheme(inUse, own)
        const b = cur || baseLook || Looks.SCHEMES[0]
        const bg = solid(b.bg, "#000000")
        editScheme({ name: freeName(qsTr("My colours")), isNew: true, startFrom: cur ? cur.name : "",
                     kind: cur ? cur.kind : (darkPage(bg) ? "dark" : "light"),
                     bg: bg, fg: solid(b.fg, bg), cursor: solid(b.cursor, bg), selection: solid(b.selection, bg),
                     selectionText: b.selectionText || "", palette: b.palette.slice(0, 16).map(x => solid(x, bg)) })
    }
    function edit(s) { message = ""; editScheme(Object.assign({}, s, { palette: s.palette.slice(), isNew: false })) }

    // The desktop's picture as a path (Main may give a file:// address)
    function wallpaperPath() {
        const w = wallpaper || ""
        return w.startsWith("file://") ? decodeURIComponent(w.slice(7)) : w
    }
    function fromWallpaper() {
        message = ""
        const path = wallpaperPath()
        if (path === "") return
        const cur = Looks.scheme(inUse, own)
        const bg = cur ? cur.bg : (baseLook ? baseLook.bg : "#000000")
        const s = SchemeTools.fromPicture(path, darkPage(bg))
        if (!s || !s.palette || s.palette.length < 16) {
            message = qsTr("Zirah couldn’t take colours from the wallpaper.")
            return
        }
        // One scheme of that name, made again from today's wallpaper
        const name = qsTr("From the wallpaper")
        TerminalApp.saveScheme(Object.assign({}, s, { name: name, from: "wallpaper" }))
        pick(name, s.kind)
    }
    function importFile() {
        message = ""
        waiting = "import-scheme"
        TerminalApp.chooseFile("import-scheme", qsTr("Import colours from another terminal"))
    }
    function imported(path) {
        const r = SchemeTools.readFile(path)
        if (!r || !r.ok || !r.scheme) {
            message = (r && r.error) ? r.error : qsTr("Zirah found no colours it can read in that file.")
            return
        }
        const file = path.split("/").pop().replace(/\.[^.]*$/, "")
        const name = freeName(r.scheme.name || file)
        TerminalApp.saveScheme(Object.assign({}, r.scheme, { name: name, from: "file" }))
        pick(name, r.scheme.kind)
    }
    Connections {
        target: TerminalApp
        function onFileChosen(purpose, path) {
            if (purpose !== pane.waiting) return
            pane.waiting = ""
            pane.imported(path)
        }
    }

    // A keyboard ring around whatever has the keyboard
    component Ring: Rectangle {
        anchors.fill: parent
        anchors.margins: -3
        radius: Theme.t.appRadius === 0 ? 0 : 10
        color: "transparent"
        border.width: 2
        border.color: Theme.c.accent
    }

    // A small caption over a group: DARK, LIGHT, YOURS
    component Caption: Text {
        topPadding: 4
        color: Theme.c.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold
        font.capitalization: Font.AllUppercase; font.letterSpacing: 0.7
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }

    // The tick on what's in use
    component Picked: Rectangle {
        width: 14; height: 14
        radius: Theme.t.appRadius === 0 ? 0 : 7
        color: Theme.c.accent
        PathIcon { anchors.centerIn: parent; size: 9; lineWidth: 3.6; path: "M5 12.5l4.5 4.5L19 7.5"; color: Theme.t.style === "mono" ? Theme.c.bg : "#FFFFFF" }
    }

    // One scheme: a few of its lines of output in its own colours, a strip of
    // six of its colours, and its name. In Mono, one bit: white on black for
    // a dark scheme, black on white for a light one.
    component SchemeCard: Item {
        id: card
        required property var modelData
        property bool editable: false
        readonly property var s: modelData
        readonly property bool on: TerminalApp.pairOn
                                   ? (s.name === TerminalApp.dayScheme || s.name === TerminalApp.nightScheme)
                                   : s.name === TerminalApp.scheme
        readonly property bool bw: pane.mono
        readonly property color bg: bw ? (s.kind === "light" ? "#FFFFFF" : "#000000") : s.bg
        readonly property color fg: bw ? (s.kind === "light" ? "#000000" : "#FFFFFF") : s.fg
        function ink(i) { return bw ? card.fg : (s.palette[i] || card.fg) }
        width: pane.cardW
        height: 68
        activeFocusOnTab: true
        Accessible.role: Accessible.RadioButton
        Accessible.name: s.name
        Accessible.checked: on
        Accessible.description: s.kind === "light" ? qsTr("Light", "colour schemes: light, not dark") : qsTr("Dark")

        Keys.onReturnPressed: pane.pick(s.name, s.kind)
        Keys.onEnterPressed: pane.pick(s.name, s.kind)
        Keys.onSpacePressed: pane.pick(s.name, s.kind)
        onActiveFocusChanged: pane.tried(activeFocus ? s.name : undefined)

        // The soft ring around the one in use (Mono: a hard one, apart from the card's own edge)
        Rectangle {
            visible: card.on
            anchors.fill: parent; anchors.margins: -3
            radius: pane.square ? 0 : 11
            color: card.bw ? "transparent" : pane.alpha(pane.c.accent, 0.25)
            border.width: card.bw ? 2 : 0
            border.color: pane.c.text
        }
        Rectangle {
            id: face
            anchors.fill: parent
            radius: pane.square ? 0 : 8
            color: card.bg
            border.width: card.on ? 2 : 1
            border.color: card.on ? pane.c.accent
                        : card.bw ? pane.c.text
                        : mouse.containsMouse ? pane.alpha(card.fg, 0.45)
                        : pane.alpha(card.s.kind === "dark" ? "#FFFFFF" : "#0F172A", pane.t.dark ? 0.14 : 0.12)
            clip: true

            // Output, as a terminal shows it: never turned round for Urdu
            Item {
                property bool upright: true
                x: 7; y: 6
                width: parent.width - 14; height: 26
                Text {
                    width: parent.width
                    textFormat: Text.StyledText
                    text: "<font color='" + card.ink(2) + "'>❯</font> ls<br/><b><font color='" + card.ink(4) + "'>src</font></b> <font color='"
                          + card.ink(2) + "'>run.sh</font> <font color='" + card.ink(1) + "'>x</font>"
                    color: card.fg
                    elide: Text.ElideRight
                    lineHeightMode: Text.FixedHeight; lineHeight: 13
                    font.family: pane.t.monoFont; font.pixelSize: 10
                }
            }
            // Six of its colours, red to cyan
            Row {
                x: 7; y: 35
                spacing: 1
                Repeater {
                    model: [1, 2, 3, 4, 5, 6]
                    Rectangle {
                        required property int modelData
                        width: (face.width - 14 - 5) / 6; height: 5
                        // (Mono: every other one hollow, as one bit can show)
                        color: card.bw && modelData % 2 === 0 ? card.bg : card.ink(modelData)
                        border.width: card.bw && modelData % 2 === 0 ? 1 : 0
                        border.color: card.fg
                    }
                }
            }
            Text {
                x: 7; y: 44
                width: parent.width - 14 - (card.editable ? 20 : 0)
                text: card.s.name
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: card.fg
                font.family: pane.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
            }
        }
        Picked {
            visible: card.on
            anchors.right: parent.right; anchors.top: parent.top
            anchors.rightMargin: 4; anchors.topMargin: 4
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onEntered: pane.tried(card.s.name)
            onExited: pane.tried(undefined)
            onClicked: pane.pick(card.s.name, card.s.kind)
        }
        // Yours: change it
        Rectangle {
            id: editButton
            visible: card.editable
            anchors.right: parent.right; anchors.bottom: parent.bottom
            anchors.rightMargin: 4; anchors.bottomMargin: 4
            width: 20; height: 20
            radius: pane.square ? 0 : 5
            color: editMouse.containsMouse || activeFocus ? pane.alpha(card.fg, 0.18) : "transparent"
            activeFocusOnTab: card.editable
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Change “%1”").arg(card.s.name)
            Keys.onReturnPressed: pane.edit(card.s)
            Keys.onEnterPressed: pane.edit(card.s)
            Keys.onSpacePressed: pane.edit(card.s)
            PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.2; path: "M4 20h4L19.5 8.5l-4-4L4 16z M13.5 6.5l4 4"; color: card.fg }
            MouseArea { id: editMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pane.edit(card.s) }
            HoverTip { target: editButton; hovered: editMouse.containsMouse; text: editButton.Accessible.name }
            Ring { visible: editButton.activeFocus; anchors.margins: -2; radius: pane.square ? 0 : 7 }
        }
        Ring { visible: card.activeFocus }
    }

    // A tile that does something: From the wallpaper, New…, Import…
    component ActionTile: Item {
        id: tile
        property string label: ""
        property string icon: ""
        property bool available: true
        property string why: ""                  // when it isn't: a word why
        default property alias picture: art.data
        signal activated()
        width: pane.cardW
        height: 68
        opacity: available ? 1 : 0.5
        activeFocusOnTab: available
        Accessible.role: Accessible.Button
        Accessible.name: label
        Accessible.description: why
        Keys.onReturnPressed: if (available) activated()
        Keys.onEnterPressed: if (available) activated()
        Keys.onSpacePressed: if (available) activated()

        Rectangle {
            anchors.fill: parent
            radius: pane.square ? 0 : 8
            color: tileMouse.containsMouse && tile.available ? pane.c.hover : "transparent"
        }
        // A dashed edge, as on the board
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                id: edge
                readonly property real r: pane.square ? 0 : 8
                readonly property real w: tile.width - 1
                readonly property real h: tile.height - 1
                strokeColor: pane.mono ? pane.c.text : pane.alpha(pane.c.text, 0.3)
                strokeWidth: pane.mono ? 1 : 1.5
                strokeStyle: ShapePath.DashLine; dashPattern: [3, 2]
                fillColor: "transparent"
                PathSvg {
                    path: "M" + (0.5 + edge.r) + " 0.5 H" + (edge.w - edge.r) + " Q" + edge.w + " 0.5 " + edge.w + " " + (0.5 + edge.r)
                          + " V" + (edge.h - edge.r) + " Q" + edge.w + " " + edge.h + " " + (edge.w - edge.r) + " " + edge.h
                          + " H" + (0.5 + edge.r) + " Q0.5 " + edge.h + " 0.5 " + (edge.h - edge.r)
                          + " V" + (0.5 + edge.r) + " Q0.5 0.5 " + (0.5 + edge.r) + " 0.5 Z"
                }
            }
        }
        Column {
            anchors.centerIn: parent
            width: parent.width - 10
            spacing: 4
            Item {
                id: art
                anchors.horizontalCenter: parent.horizontalCenter
                width: childrenRect.width > 0 ? childrenRect.width : 18
                height: childrenRect.height > 0 ? childrenRect.height : 18
                PathIcon {
                    visible: tile.icon !== ""
                    size: 18; lineWidth: 2.2
                    path: tile.icon
                    color: pane.c.muted
                }
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: tile.label
                elide: Text.ElideRight
                color: pane.c.muted
                font.family: pane.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        MouseArea {
            id: tileMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: tile.available
            cursorShape: Qt.PointingHandCursor
            onClicked: tile.activated()
        }
        Ring { visible: tile.activeFocus }
    }

    // A switch with its words, the whole line pressable and reachable by Tab
    component SwitchLine: Item {
        id: line
        property bool checked: false
        property string text: ""
        property string detail: ""
        signal toggled(bool on)
        width: parent ? parent.width : 0
        height: Math.max(24, texts.implicitHeight) + 8
        activeFocusOnTab: true
        Accessible.role: Accessible.CheckBox
        Accessible.name: text
        Accessible.description: detail
        Accessible.checked: checked
        Keys.onSpacePressed: toggled(!checked)
        Keys.onReturnPressed: toggled(!checked)
        Keys.onEnterPressed: toggled(!checked)
        Toggle {
            id: knob
            y: 4
            name: line.text
            Accessible.ignored: true      // (the line speaks for it)
            checked: line.checked
            onToggled: (on) => line.toggled(on)
        }
        Column {
            id: texts
            x: knob.width + 10; y: 5
            width: parent.width - x
            spacing: 2
            Text {
                width: parent.width
                text: line.text
                wrapMode: Text.Wrap
                color: pane.c.text
                font.family: pane.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Text {
                width: parent.width
                visible: text !== ""
                text: line.detail
                wrapMode: Text.Wrap
                color: pane.c.muted
                font.family: pane.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        MouseArea { x: knob.width; width: parent.width - x; height: parent.height; cursorShape: Qt.PointingHandCursor; onClicked: line.toggled(!line.checked) }
        Ring { visible: line.activeFocus; anchors.margins: -2 }
    }

    Column {
        id: col
        width: parent.width
        spacing: 8

        // ---- Match the desktop: the theme's own terminal colours
        Item {
            id: matchRow
            readonly property bool on: TerminalApp.scheme === "" && !TerminalApp.pairOn
            readonly property var l: pane.baseLook
            width: parent.width
            // Taller when its words are (Urdu's script stands higher than Latin letters)
            height: Math.max(46, matchWords.implicitHeight + 14)
            activeFocusOnTab: true
            Accessible.role: Accessible.RadioButton
            Accessible.name: qsTr("Match the desktop")
            Accessible.description: matchDetail.text
            Accessible.checked: on
            Keys.onReturnPressed: pane.matchDesktop()
            Keys.onEnterPressed: pane.matchDesktop()
            Keys.onSpacePressed: pane.matchDesktop()
            onActiveFocusChanged: pane.tried(activeFocus ? "" : undefined)

            Rectangle {
                anchors.fill: parent
                radius: pane.square ? 0 : 8
                color: matchRow.on ? pane.accSoft : (matchMouse.containsMouse ? pane.c.hover : pane.c.card)
                border.width: matchRow.on ? 2 : 1
                border.color: matchRow.on ? pane.c.accent : pane.c.cardBorder
            }
            // The desktop's page, small
            Rectangle {
                id: matchPage
                x: 7; anchors.verticalCenter: parent.verticalCenter
                width: 52; height: 32
                radius: pane.square ? 0 : 5
                color: matchRow.l ? (pane.mono ? "#000000" : matchRow.l.bg) : "#0F172A"
                border.width: 1
                border.color: pane.mono ? pane.c.text : pane.alpha(pane.c.text, 0.15)
                Item {
                    property bool upright: true
                    x: 5; y: 4
                    width: parent.width - 10; height: parent.height - 8
                    Text {
                        textFormat: Text.StyledText
                        text: matchRow.l ? "<font color='" + (pane.mono ? "#FFFFFF" : matchRow.l.palette[2]) + "'>❯</font> ls" : ""
                        color: matchRow.l ? (pane.mono ? "#FFFFFF" : matchRow.l.fg) : "#FFFFFF"
                        font.family: pane.t.monoFont; font.pixelSize: 10
                    }
                    Row {
                        y: 16; spacing: 1
                        Repeater {
                            model: [1, 2, 3, 4, 5, 6]
                            Rectangle {
                                required property int modelData
                                width: 6; height: 4
                                color: !matchRow.l ? "transparent" : pane.mono ? "#FFFFFF" : matchRow.l.palette[modelData]
                            }
                        }
                    }
                }
            }
            Column {
                id: matchWords
                anchors.left: matchPage.right; anchors.leftMargin: 10
                anchors.right: parent.right; anchors.rightMargin: 28
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text {
                    width: parent.width
                    text: qsTr("Match the desktop")
                    elide: Text.ElideRight
                    color: pane.c.text
                    font.family: pane.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
                Text {
                    id: matchDetail
                    width: parent.width
                    text: qsTr("%1 now; changes with your theme").arg(pane.themeName)
                    elide: Text.ElideRight
                    color: pane.c.muted
                    font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Picked {
                visible: matchRow.on
                anchors.right: parent.right; anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
            }
            MouseArea {
                id: matchMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onEntered: pane.tried("")
                onExited: pane.tried(undefined)
                onClicked: pane.matchDesktop()
            }
            Ring { visible: matchRow.activeFocus }
        }

        Caption { text: qsTr("Dark") }
        Grid {
            columns: pane.columns
            spacing: pane.gap
            Repeater { model: pane.dark; delegate: SchemeCard {} }
        }

        Caption { text: qsTr("Light", "colour schemes: light, not dark") }
        Grid {
            columns: pane.columns
            spacing: pane.gap
            Repeater { model: pane.light; delegate: SchemeCard {} }
        }

        Caption { text: qsTr("Yours") }
        Grid {
            columns: pane.columns
            spacing: pane.gap
            Repeater { model: pane.own; delegate: SchemeCard { editable: true } }
            ActionTile {
                label: qsTr("From the wallpaper")
                available: pane.wallpaperPath() !== ""
                why: available ? qsTr("Colours taken from your desktop’s picture") : qsTr("Your desktop shows its theme’s drawing, not a picture")
                onActivated: pane.fromWallpaper()
                // The wallpaper itself, small
                Rectangle {
                    width: 34; height: 20
                    radius: pane.square ? 0 : 4
                    color: "transparent"
                    border.width: 1
                    border.color: pane.mono ? pane.c.text : pane.alpha(pane.c.text, 0.2)
                    clip: true
                    Wallpaper { anchors.fill: parent; anchors.margins: 1 }
                }
            }
            ActionTile {
                label: qsTr("New…")
                icon: "M12 5v14 M5 12h14"
                onActivated: pane.newScheme()
            }
            ActionTile {
                label: qsTr("Import…")
                icon: "M12 4v11 M7.5 10.5L12 15l4.5-4.5 M5 15v4h14v-4"
                why: qsTr("A colours file from iTerm2, Ghostty, Windows Terminal, kitty, Alacritty, WezTerm, Xresources or base16")
                onActivated: pane.importFile()
            }
        }
        Text {
            width: parent.width
            visible: pane.message !== ""
            text: pane.message
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: pane.warnInk
            font.family: pane.t.font; font.pixelSize: Theme.fs(12)
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }

        Item { width: 1; height: 2 }
        SwitchLine {
            checked: TerminalApp.pairOn
            text: qsTr("Light by day, dark at night")
            // (the names stay whole in a right-to-left sentence)
            detail: TerminalApp.pairOn
                    ? qsTr("Day: %1 · Night: %2. Click a light scheme for the day, a dark one for the night.")
                          .arg("\u2068%1\u2069".arg(TerminalApp.dayScheme || qsTr("the desktop’s")))
                          .arg("\u2068%1\u2069".arg(TerminalApp.nightScheme || qsTr("the desktop’s")))
                    : qsTr("Follows the desktop’s dark mode.")
            onToggled: pane.togglePair()
        }
        Text {
            width: parent.width
            text: qsTr("Point at a scheme to try it on the page. Click to keep it.")
            wrapMode: Text.Wrap
            color: pane.c.muted
            font.family: pane.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
}
