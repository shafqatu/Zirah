import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint

// Keyboard & Mouse › Mac keyboard, while one is plugged in or paired: the
// keyboard's bottom-left corner drawn, with what fn, ⌃, ⌥ and ⌘ do now
// (changing as the switch does); ⌘ Command as on a Mac, or the Super key as
// on a PC keyboard; the top row's brightness, sound and the rest first, or
// F1–F12; and the shortcuts people know from a Mac. Wayfire's ferrix-input
// options (Input.macKeys, Input.fnKeysFirst) do the work.
Card {
    id: card
    property var host
    padding: 16
    spacing: 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: Paint.hue("#64748B", t, c)
    readonly property var boards: Input.macKeyboards
    readonly property bool mac: Input.macKeys
    readonly property bool fnFirst: Input.fnKeysFirst
    readonly property var noFn: boards.filter((b) => !b.hasFnKey)
    readonly property bool fnUnread: boards.length > 0 && noFn.length === boards.length    // no keyboard here can send fn
    readonly property var others: boards.filter((b) => !b.apple)
    function names(list) {
        const m = list.map((b) => b.model)
        return m.length <= 1 ? (m[0] || "") : qsTr("%1 and %2").arg(m.slice(0, -1).join(", ")).arg(m[m.length - 1])
    }

    // The keyboard's colours: aluminium and white keys, or dark keys at night
    readonly property color body: c.mono ? c.bg : t.bevel ? Paint.mix(t.bevelDark, "#FFFFFF", 0.3) : t.dark ? "#121215" : "#C9CED6"
    readonly property color bodyEdge: c.mono ? c.text : t.bevel ? t.bevelDark : t.dark ? "#000000" : "#AAB1BC"
    readonly property color keyFill: c.mono ? c.bg : t.bevel ? c.sBg : t.dark ? "#2F2F35" : "#FFFFFF"
    readonly property color keyEdge: c.mono ? c.text : t.bevel ? t.bevelDark : t.dark ? "#050506" : "#9AA3B0"
    readonly property color keyInk: c.mono ? c.text : t.bevel ? c.text : t.dark ? "#EDEDF0" : "#1E293B"
    readonly property color litFill: c.mono ? c.text : Paint.mix(c.accent, keyFill, t.dark ? 0.55 : 0.82)
    readonly property color litInk: c.mono ? c.bg : t.dark ? Paint.mix(c.accent, "#FFFFFF", 0.35) : c.accent

    component Small: Text { color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Section: Text {
        color: card.c.mono ? card.c.text : card.hue.ink
        font.family: card.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.7
        topPadding: 14; bottomPadding: 8
    }
    component LinkText: Text {
        id: lt
        signal clicked()
        color: card.c.accent
        font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
        font.underline: card.c.mono || ltMouse.containsMouse
        Accessible.role: Accessible.Button
        Accessible.name: text
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }
    // A key of the drawn keyboard, as Apple prints them: the symbol at the top
    // right, the word at the bottom left (fn: its globe at the bottom left)
    component MacKey: Rectangle {
        id: mk
        property real units: 1
        property real u: 60
        property real gap: 6
        property string sym: ""
        property string word: ""
        property string glyph: ""
        property bool lit: false
        width: u * units - gap; height: u - gap
        radius: card.c.square ? 0 : Math.round(u * 0.11)
        color: lit ? card.litFill : card.keyFill
        border.width: card.c.mono || lit ? 1 : 0
        border.color: card.c.mono ? card.c.text : Paint.alpha(card.c.accent, 0.7)
        Behavior on color { ColorAnimation { duration: Theme.dur } }
        // The key's lower edge
        Rectangle { visible: !card.c.mono; anchors.bottom: parent.bottom; width: parent.width; height: 2; radius: parent.radius; color: card.keyEdge; opacity: card.t.dark ? 0.9 : 0.5 }
        Text {
            anchors.right: parent.right; anchors.rightMargin: Math.round(mk.u * 0.12); y: Math.round(mk.u * 0.08)
            text: mk.sym
            color: mk.lit ? card.litInk : card.keyInk
            font.family: card.t.font; font.pixelSize: Math.round(mk.u * 0.26); font.weight: mk.lit ? Font.Bold : Font.Medium
        }
        Text {
            visible: mk.glyph === ""
            x: Math.round(mk.u * 0.12); anchors.bottom: parent.bottom; anchors.bottomMargin: Math.round(mk.u * 0.1)
            text: mk.word
            color: mk.lit ? card.litInk : card.keyInk
            font.family: card.t.font; font.pixelSize: Math.max(8, Math.round(mk.u * 0.16)); font.weight: mk.lit ? Font.DemiBold : Font.Normal
        }
        KeyGlyph {
            visible: mk.glyph !== ""
            x: Math.round(mk.u * 0.12); anchors.bottom: parent.bottom; anchors.bottomMargin: Math.round(mk.u * 0.11)
            kind: mk.glyph; size: Math.round(mk.u * 0.24); lineWidth: 1.8
            color: mk.lit ? card.litInk : card.keyInk
        }
    }
    // A key of the top row: its picture and its F-number, one of them first
    component TopKey: Rectangle {
        id: tk
        property string glyph: ""
        property string fname: ""
        property bool fFirst: false
        property real w: 30
        width: w; height: 32
        radius: card.c.square ? 0 : 4
        color: card.keyFill
        border.width: card.c.mono ? 1 : 0; border.color: card.c.text
        Rectangle { visible: !card.c.mono; anchors.bottom: parent.bottom; width: parent.width; height: 1.5; radius: parent.radius; color: card.keyEdge; opacity: card.t.dark ? 0.9 : 0.5 }
        // Picture first: the picture large, the F-number small under it
        KeyGlyph {
            visible: tk.glyph !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            y: tk.fFirst ? 3 : 4
            kind: tk.glyph; size: tk.fFirst ? 9 : 15; lineWidth: tk.fFirst ? 2.4 : 2
            color: card.keyInk
            opacity: tk.fFirst && !card.c.mono ? 0.55 : 1      // (Mono has no greys: smaller only)
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: tk.glyph === "" ? 8 : tk.fFirst ? 3 : 2
            text: tk.fname
            color: card.keyInk
            opacity: tk.fFirst || tk.glyph === "" || card.c.mono ? 1 : 0.55
            font.family: card.t.font
            font.pixelSize: tk.fFirst || tk.glyph === "" ? Theme.fs(10.5) : 7.5
            font.weight: tk.fFirst ? Font.DemiBold : Font.Normal
        }
    }
    // A picture to choose, with a ring and a tick when chosen
    component Choice: Rectangle {
        id: choice
        property bool on
        property string name
        signal picked()
        radius: card.c.itemRadius
        color: on ? (card.c.mono ? card.c.bg : Paint.alpha(card.c.accent, card.t.dark ? 0.16 : 0.07))
                  : choiceMouse.containsMouse ? Paint.mix(card.c.mono ? card.c.bg : card.c.card, card.c.text, 0.04) : (card.c.mono ? card.c.bg : card.c.card)
        border.width: on ? 2 : 1
        border.color: on ? (card.c.mono ? card.c.text : card.c.accent) : card.c.cardBorder
        activeFocusOnTab: true
        Keys.onReturnPressed: picked()
        Keys.onSpacePressed: picked()
        MouseArea { id: choiceMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: choice.picked() }
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.checked: on
    }
    component Tick: Rectangle {
        property bool on
        width: 18; height: 18; radius: card.c.square ? 0 : 9
        color: on ? (card.c.mono ? card.c.text : card.c.accent) : "transparent"
        border.width: on ? 0 : 1.5; border.color: card.c.mono ? card.c.text : Paint.alpha(card.c.text, 0.35)
        Text { anchors.centerIn: parent; visible: parent.on; text: "✓"; color: card.c.mono ? card.c.bg : card.t.onAccent; font.pixelSize: 11; font.bold: true }
    }
    component Cap: Rectangle {
        property alias text: capText.text
        width: Math.max(22, capText.implicitWidth + 10); height: 22
        radius: card.c.square ? 0 : 5
        color: card.c.mono ? card.c.bg : card.keyFill
        border.width: 1; border.color: card.c.mono ? card.c.text : Paint.alpha(card.c.text, card.t.dark ? 0.28 : 0.2)
        Rectangle { visible: !card.c.mono && !card.c.square; anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter; width: parent.width - 2; height: 1; color: Paint.alpha(card.c.text, 0.2) }
        Text { id: capText; anchors.centerIn: parent; anchors.verticalCenterOffset: -0.5; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium }
    }

    // ---- What it is ----
    Item {
        width: parent.width; height: Math.max(badge.height, head.implicitHeight) + 12
        Rectangle {
            id: badge
            width: 42; height: 42
            radius: card.c.square ? 0 : 10
            color: card.c.mono ? card.c.bg : card.hue.soft
            border.width: card.c.mono ? 1 : 0; border.color: card.c.text
            Text { anchors.centerIn: parent; text: "⌘"; color: card.c.mono ? card.c.text : card.hue.ink; font.family: card.t.font; font.pixelSize: 23; font.weight: Font.Medium }
        }
        Column {
            id: head
            x: badge.width + 12; anchors.verticalCenter: badge.verticalCenter
            width: parent.width - x
            spacing: 1
            Text { text: qsTr("Mac keyboard"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
            Small {
                width: parent.width
                text: card.boards.length > 1 ? qsTr("%1 are connected.").arg(card.names(card.boards)) : qsTr("%1 is connected.").arg(card.names(card.boards))
            }
            // A keyboard marked as a Mac keyboard by hand (not Apple's): undo it
            Repeater {
                model: card.others
                delegate: LinkText {
                    required property var modelData
                    topPadding: 2
                    text: qsTr("%1 isn’t a Mac keyboard").arg(modelData.name)
                    onClicked: Input.setMacKeyboard(modelData.name, false)
                }
            }
        }
    }

    // ---- The keys, drawn: what each does now ----
    Rectangle {
        id: pic
        width: parent.width
        height: labels.y + labels.height + 16
        radius: card.c.itemRadius
        color: card.c.mono ? card.c.bg : card.hue.wash
        Accessible.role: Accessible.Graphic
        Accessible.name: callouts.model.map((k) => (k.title || k.sym) + ": " + k.sub).join(". ")

        readonly property real u: Math.round(Math.min(68, Math.max(52, (width - 80) / 10.5)))
        readonly property real gap: Math.round(u * 0.09)
        readonly property real slabPad: Math.round(u * 0.17)
        // The bottom row's keys: their left edges and widths (from the keyboard's edge)
        readonly property var keyX: [0, u, 2 * u, 3 * u]
        readonly property var keyW: [u - gap, u - gap, u - gap, 1.25 * u - gap]
        readonly property real rowTop: slab.y + slabPad + u      // the bottom row's top, in the picture
        readonly property real keyBottom: rowTop + u - gap
        readonly property real lineTop: slab.y + slab.height + 12
        readonly property real colGap: 14
        readonly property real colW: (width - 32 - 3 * colGap) / 4
        function keyCenter(i) { return slab.x + slabPad + keyX[i] + keyW[i] / 2 }
        function colX(i) { return 16 + i * (colW + colGap) }

        // (Only the keyboard is clipped: a clip on a fractional pixel row ate the picture's bottom edge)
        Item {
            anchors.fill: parent
            clip: true
            // The keyboard's corner: the row above cut off by the picture's top,
            // the space bar running off to the right
            Rectangle {
                id: slab
                x: 26; y: -Math.round(pic.u * 0.52) - pic.slabPad
                width: pic.width + 60
                height: pic.slabPad * 2 + pic.u * 2 - pic.gap
                radius: card.c.square ? 0 : Math.round(pic.u * 0.26)
                color: card.body
                border.width: card.c.mono ? 2 : 1; border.color: card.bodyEdge
                Column {
                    property bool upright: true      // (shift on the left, in every language)
                    x: pic.slabPad; y: pic.slabPad
                    spacing: pic.gap
                    Row {
                        spacing: pic.gap
                        MacKey { u: pic.u; gap: pic.gap; units: 2.25; word: "shift"; sym: "⇧" }
                        Repeater { model: 11; delegate: MacKey { u: pic.u; gap: pic.gap } }
                    }
                    Row {
                        spacing: pic.gap
                        MacKey { u: pic.u; gap: pic.gap; sym: "fn"; glyph: "globe" }
                        MacKey { u: pic.u; gap: pic.gap; sym: "⌃"; word: "control"; lit: !card.mac }
                        MacKey { u: pic.u; gap: pic.gap; sym: "⌥"; word: "option" }
                        MacKey { u: pic.u; gap: pic.gap; units: 1.25; sym: "⌘"; word: "command"; lit: card.mac }
                        MacKey { u: pic.u; gap: pic.gap; units: 5 }
                        MacKey { u: pic.u; gap: pic.gap; units: 1.25; sym: "⌘"; word: "command"; lit: card.mac }
                        MacKey { u: pic.u; gap: pic.gap; sym: "⌥"; word: "option" }
                    }
                }
            }
            // The keyboard fades out to the right
            Rectangle {
                visible: !card.c.mono && !card.t.bevel
                anchors.right: parent.right; anchors.rightMargin: 1
                y: 1; width: 150; height: pic.lineTop - 2
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Paint.alpha(card.hue.wash, 0) }
                    GradientStop { position: 0.85; color: card.hue.wash }
                }
            }
        }

        // Leader lines from each key down to what it does: the rightmost key's
        // runs highest so none of them cross
        Repeater {
            id: callouts
            model: [
                { sym: "fn", glyph: "globe", title: qsTr("Top row"),
                  sub: card.fnUnread ? qsTr("This keyboard can’t send fn to Ferrix yet (see the top row below)")
                     : card.fnFirst ? qsTr("Hold fn for brightness, sound and the rest; fn+E: emoji")
                     : qsTr("Hold fn for F1–F12; fn+E: emoji"), level: 1 },
                { sym: "⌃", title: card.mac ? qsTr("Control") : qsTr("Ctrl"),
                  sub: card.mac ? qsTr("⌃C stops a program in Terminal; ⌃← ⌃→ change desktop") : qsTr("Shortcuts, as on a PC: Ctrl+C copies"), level: 2 },
                { sym: "⌥", title: qsTr("Alt"), sub: card.mac ? qsTr("⌥← ⌥→ jump a word") : qsTr("Alt, as on a PC keyboard"), level: 1 },
                { sym: "⌘", title: card.mac ? qsTr("Shortcuts") : qsTr("Super"),
                  sub: card.mac ? qsTr("⌘C copies, ⌘V pastes, ⌘Space searches") : qsTr("The desktop’s key, as on a PC: ⌘T opens Terminal"), level: 0 }]
            delegate: Item {
                id: co
                required property var modelData
                required property int index
                readonly property real kx: Math.round(pic.keyCenter(index))
                readonly property real lx: Math.round(pic.colX(index) + 11)
                readonly property real ly: Math.round(pic.lineTop + modelData.level * 9)
                readonly property real endY: pic.lineTop + 34
                readonly property bool on: (index === 3 && card.mac) || (index === 1 && !card.mac)
                readonly property color ink: card.c.mono ? card.c.text : on ? card.c.accent : card.hue.line
                anchors.fill: parent
                // A dot on the key
                Rectangle { x: co.kx - 3; y: pic.keyBottom - 9; width: 6; height: 6; radius: 3; color: co.ink }
                Rectangle { x: co.kx - 0.75; y: pic.keyBottom - 6; width: 1.5; height: co.ly - pic.keyBottom + 6.75; color: co.ink }
                Rectangle { x: Math.min(co.kx, co.lx) - 0.75; y: co.ly - 0.75; width: Math.abs(co.lx - co.kx) + 1.5; height: 1.5; color: co.ink }
                Rectangle { x: co.lx - 0.75; y: co.ly; width: 1.5; height: co.endY - co.ly; color: co.ink }
            }
        }
        Row {
            id: labels
            x: 16; y: pic.lineTop + 34
            spacing: pic.colGap
            Repeater {
                model: callouts.model
                delegate: Column {
                    required property var modelData
                    required property int index
                    readonly property bool on: (index === 3 && card.mac) || (index === 1 && !card.mac)
                    width: pic.colW
                    spacing: 4
                    id: label
                    // The key's symbol on a small cap, then what it does
                    Row {
                        spacing: 7
                        Rectangle {
                            width: Math.max(22, symText.implicitWidth + 10) + (symGlyph.visible ? 16 : 0); height: 20
                            radius: card.c.square ? 0 : 5
                            color: label.on ? (card.c.mono ? card.c.text : card.litFill) : card.keyFill
                            border.width: 1; border.color: card.c.mono ? card.c.text : label.on ? Paint.alpha(card.c.accent, 0.7) : Paint.alpha(card.c.text, card.t.dark ? 0.28 : 0.2)
                            Row {
                                anchors.centerIn: parent
                                spacing: 4
                                Text { id: symText; anchors.verticalCenter: parent.verticalCenter; text: label.modelData.sym
                                       color: label.on ? card.litInk : card.keyInk; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                                KeyGlyph { id: symGlyph; visible: !!label.modelData.glyph; anchors.verticalCenter: parent.verticalCenter
                                           kind: label.modelData.glyph || ""; size: 12; lineWidth: 2; color: card.keyInk }
                            }
                        }
                        Text {
                            visible: label.modelData.title !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            text: label.modelData.title
                            color: label.on && !card.c.mono ? card.c.accent : card.c.text
                            font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                    }
                    Small { width: parent.width; text: parent.modelData.sub; lineHeight: 1.1 }
                }
            }
        }
        // The picture's edge, over the keyboard running off it
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "transparent"
            border.width: 1; border.color: card.c.mono ? card.c.text : card.hue.border
        }
    }

    // ---- ⌘ as on a Mac ----
    Item {
        width: parent.width; height: Math.max(macCol.implicitHeight, macSwitch.height) + 24
        Column {
            id: macCol
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - macSwitch.width - 20
            spacing: 2
            Text { text: qsTr("⌘ Command works as on a Mac"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
            Small {
                width: parent.width
                text: card.mac ? qsTr("⌘C copies, ⌘Q closes the window, ⌘Space searches; in Terminal too, where ⌃C still stops a program. Off: ⌘ is the Super key, as on a PC keyboard.")
                               : qsTr("Off: ⌘ is the Super key, as on a PC keyboard, and Ctrl does the shortcuts. On: ⌘C copies, ⌘Q closes the window, ⌘Space searches.")
            }
        }
        Toggle {
            id: macSwitch
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            name: qsTr("⌘ Command works as on a Mac")
            checked: card.mac
            onToggled: (on) => Input.set("macKeys", on)
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: card.c.divider }
    }

    // ---- The top row ----
    Section { text: qsTr("THE TOP ROW") }
    Column {
        width: parent.width
        spacing: 8
        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("The top row")
        Repeater {
            model: [{ fFirst: false, title: qsTr("Brightness, sound and more"),
                      sub: card.fnUnread ? qsTr("No F1–F12 from this keyboard yet") : qsTr("Hold fn for F1–F12") },
                    { fFirst: true, title: qsTr("F1–F12"),
                      sub: card.fnUnread ? qsTr("No brightness or sound keys from this keyboard yet") : qsTr("Hold fn for brightness, sound and more") }]
            delegate: Choice {
                id: rowChoice
                required property var modelData
                width: parent.width; height: 62
                on: card.fnFirst === modelData.fFirst
                name: modelData.title
                onPicked: Input.set("fnKeysFirst", modelData.fFirst)
                // The row of keys on its strip of keyboard
                Rectangle {
                    id: strip
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    readonly property real kw: Math.floor((Math.min(520, rowChoice.width * 0.64) - 14 - 12 * 3) / 13.4)
                    width: topRow.width + 12; height: 44
                    radius: card.c.square ? 0 : 7
                    color: card.body
                    border.width: card.c.mono ? 1 : 0; border.color: card.c.text
                    Row {
                        id: topRow
                        x: 6; anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        TopKey { w: Math.round(strip.kw * 1.4); fname: "esc"; fFirst: rowChoice.modelData.fFirst }
                        Repeater {
                            model: ["dim", "bright", "overview", "search", "mic", "moon", "prev", "play", "next", "mute", "voldown", "volup"]
                            delegate: TopKey {
                                required property string modelData
                                required property int index
                                w: strip.kw
                                glyph: modelData
                                fname: "F" + (index + 1)
                                fFirst: rowChoice.modelData.fFirst
                            }
                        }
                    }
                }
                Column {
                    x: strip.x + strip.width + 16; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 40
                    spacing: 1
                    Text { width: parent.width; elide: Text.ElideRight; text: rowChoice.modelData.title
                           color: rowChoice.on && !card.c.mono ? card.c.accent : card.c.text
                           font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Small { width: parent.width; text: rowChoice.modelData.sub }
                }
                Tick { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; on: rowChoice.on }
            }
        }
        // The USB-C ones with Touch ID: Linux 6.12 can't see their fn key yet
        Rectangle {
            visible: card.noFn.length > 0
            width: parent.width; height: noFnText.implicitHeight + 16
            radius: card.c.itemRadius
            color: card.c.mono ? card.c.bg : card.hue.wash
            border.width: 1; border.color: card.c.mono ? card.c.text : card.hue.border
            Rectangle {
                id: infoDot
                x: 10; y: 9
                width: 16; height: 16; radius: 8
                color: card.c.mono ? card.c.text : card.hue.ink
                Text { anchors.centerIn: parent; text: "i"; color: card.c.bg; font.family: card.t.font; font.pixelSize: 11; font.bold: true }
            }
            Text {
                id: noFnText
                x: infoDot.x + infoDot.width + 9; y: 8
                width: parent.width - x - 12
                wrapMode: Text.Wrap
                text: qsTr("The %1 can’t tell Ferrix when fn is held yet, so its top row gives only %2.")
                        .arg(card.names(card.noFn))
                        .arg(card.fnFirst ? qsTr("F1–F12") : qsTr("brightness, sound and the rest"))
                color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // ---- What a Mac's shortcuts do here ----
    Column {
        visible: card.mac
        width: parent.width
        Section { text: qsTr("SHORTCUTS YOU KNOW FROM A MAC") }
        Grid {
            id: sheet
            width: parent.width
            columns: 2
            columnSpacing: 24
            readonly property real colW: (width - columnSpacing) / 2
            Repeater {
                model: [{ keys: ["⌘", "Space"], what: qsTr("Search") },
                        { keys: ["⌃", "↑"], what: qsTr("All desktops") },
                        { keys: ["⌘", "Tab"], what: qsTr("Switch between windows") },
                        { keys: ["⌃", "↓"], what: qsTr("All windows on this desktop") },
                        { keys: ["⇧", "⌘", "4"], what: qsTr("Picture of an area"), also: qsTr("⇧⌘3 the screen, ⇧⌘5 more; add ⌃ to copy it") },
                        { keys: ["⌃", "←", "→"], what: qsTr("Previous or next desktop") },
                        { keys: ["⌘", "Q"], what: qsTr("Close the window") },
                        { keys: ["⌃", "⌘", "Q"], what: qsTr("Lock the screen") },
                        { keys: ["⌥", "⌘", "Esc"], what: qsTr("Task Manager") },
                        { keys: ["⌃", "⌘"], plus: true, what: qsTr("Ferrix’s Super shortcut for that key"), also: qsTr("⌃⌘T opens Terminal, ⌃⌘L locks") }]
                delegate: Item {
                    id: sc
                    required property var modelData
                    required property int index
                    width: sheet.colW
                    height: Math.max(34, whatCol.implicitHeight + 12)
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.keys.join(" ") + (modelData.plus ? " " + qsTr("and a key") : "") + ": " + modelData.what
                    Rectangle { visible: sc.index >= 2; width: parent.width; height: 1; color: card.c.divider }
                    Row {
                        id: capsRow
                        anchors.verticalCenter: parent.verticalCenter
                        width: 104
                        spacing: 3
                        Repeater { model: sc.modelData.keys; delegate: Cap { required property string modelData; text: modelData } }
                        Text { visible: sc.modelData.plus === true; anchors.verticalCenter: parent.verticalCenter; leftPadding: 2
                               text: qsTr("+ key"); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Column {
                        id: whatCol
                        x: capsRow.width + 8; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x
                        Text { width: parent.width; wrapMode: Text.Wrap; text: sc.modelData.what; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5) }
                        Small { visible: !!sc.modelData.also; width: parent.width; text: sc.modelData.also || ""; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }
    }
}
