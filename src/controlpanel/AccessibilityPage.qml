import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Accessibility (canvas board AccessibilityMore, step
// "Accessibility"; the sizes and looks from "Control Panel: Everyday"):
//   - "Already here": what Zirah had before, as chips (each scrolls to its
//     setting further down);
//   - four parts, each a card with a live picture, a switch and "Set up ›":
//     the screen reader (Orca from its add-on, drawn by Zirah: ReaderPage),
//     the on-screen keyboard (OskPage), sticky, slow and bounce keys
//     (TypingHelpPage) and captions with visual alerts (HearingPage);
//   - text and pointer sizes with a live preview, zoom, and four looks each
//     shown in a small picture: high contrast (the Mono look), inverted
//     colours (Super+Ctrl+I), less motion, less glass.
// The four parts open as sub-pages here ("accessibility/reader", "/keyboard",
// "/keys" or "/typing", "/hearing"; `go("")` comes back). Everything applies
// at once (the shell keeps it: shell.json "prefs", "textSize",
// "reduceMotion"; zoom and inverted colours are Wayfire's own plugins, the
// keys Zirah's zirah-a11y plugin).
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: Paint.hue("#3B82F6", t, c)
    readonly property var prefs: Appearance.prefs
    function pref(key, fallback) { const v = prefs[key]; return v === undefined ? fallback : v }
    function set(key, value) { const why = ControlPanel.setPref(key, value); if (why && host) host.toast(why) }
    readonly property string textSize: Appearance.textSize || "Default"
    readonly property real textScale: Theme.scaleFor(textSize)
    // The same setting as Keyboard & Mouse › Pointer size (Wayfire's own)
    readonly property int pointerPx: Input.cursorSize || 24
    readonly property bool still: Appearance.reduceMotion === true

    // ---- the sub-pages ------------------------------------------------------------
    property string view: ""                // "", "reader", "keyboard", "keys", "hearing"
    readonly property var views: ({ reader: "ReaderPage.qml", keyboard: "OskPage.qml", keys: "TypingHelpPage.qml", hearing: "HearingPage.qml" })
    function go(v) {
        view = views[v] ? v : ""
        let p = page.parent
        while (p && p.contentY === undefined) p = p.parent
        if (p) p.contentY = 0
    }
    // "reader", "keyboard", "keys" (also "typing"), "hearing", "hearing/on"
    function openSub(s) {
        const parts = String(s).split("/")
        go(parts[0] === "typing" ? "keys" : parts[0])
        if (view === "hearing" && parts[1] === "on") Qt.callLater(() => sub.item && sub.item.turnOn && sub.item.turnOn(true))
    }
    onHostChanged: if (host && host.subPage) Qt.callLater(() => page.openSub(host.subPage))
    Connections {
        target: ControlPanel
        function onPageRequested(p) {
            if (p === "accessibility") page.go("")
            else if (String(p).startsWith("accessibility/")) page.openSub(p.slice(14))
        }
    }

    // The four parts' switches
    readonly property bool readerOn: pref("a11y.reader", false) === true
    readonly property bool oskOn: pref("a11y.osk", false) === true
    readonly property bool keysOn: pref("a11y.sticky", false) === true || pref("a11y.slow", false) === true || pref("a11y.bounce", false) === true
    readonly property bool captionsOn: pref("a11y.captions", false) === true
    readonly property bool hearingOn: captionsOn || pref("a11y.alert", "none") !== "none"
    function turn(kind, on) {
        if (kind === "reader") set("a11y.reader", on)
        else if (kind === "osk") set("a11y.osk", on)
        else if (kind === "keys") {
            // On: sticky keys, the one most people mean (Shift five times
            // does the same); off: all three
            if (on) set("a11y.sticky", true)
            else { set("a11y.sticky", false); set("a11y.slow", false); set("a11y.bounce", false) }
        } else if (kind === "hearing") {
            if (on) {
                // A flash of the window, and captions; their page asks for
                // the speech model first if it isn't here yet
                if (pref("a11y.alert", "none") === "none") set("a11y.alert", "window")
                openSub("hearing/on")
            } else { set("a11y.captions", false); set("a11y.alert", "none") }
        }
    }

    component Pointer: Shape {
        property bool upright: true      // (the real pointer isn't turned either)
        property real px: 24
        width: px * 13 / 17; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            scale: Qt.size(px / 17, px / 17)
            fillColor: page.c.mono ? page.c.text : "#0F172A"
            strokeColor: page.c.mono ? page.c.bg : "#FFFFFF"
            strokeWidth: 1.1
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: "M1 1v13l3.4-3.1 2.4 5.3 2.3-1-2.4-5.2h4.6z" }
        }
    }
    component Choice: Rectangle {
        id: choice
        property bool on
        property string name
        property string tip: ""      // when it shows only a picture (the pointers): its name
        signal picked()
        radius: page.c.itemRadius
        color: on ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, 0.08)) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: on ? 2 : 1
        border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.cardBorder
        MouseArea { id: choiceMouse; anchors.fill: parent; hoverEnabled: choice.tip !== ""; cursorShape: Qt.PointingHandCursor; onClicked: choice.picked() }
        HoverTip { target: choice; hovered: choiceMouse.containsMouse; text: choice.tip }
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.checked: on
    }
    // A keycap as each look draws keys (the board's "kc")
    component Cap: Rectangle {
        id: cap
        property string label
        property bool down: false
        property real h: 36
        property real fontPx: 14
        readonly property string st: page.t.style || ""
        width: Math.max(h, capText.implicitWidth + 20); height: h
        radius: page.c.square ? 0 : (st === "gray" ? 3 : 6)
        color: down ? (page.c.mono ? page.c.text : st === "unix" ? "#5D6F99" : st === "gray" ? "#3F3FA0" : page.c.accent)
                    : (page.c.mono ? page.c.bg : st === "unix" ? "#C3C7D2" : st === "gray" ? "#EEEEEE" : Paint.isDark(page.c) ? Qt.rgba(1, 1, 1, 0.10) : "#FFFFFF")
        border.width: 1
        border.color: page.c.mono || st === "gray" ? "#000000" : st === "unix" ? "#2A2D38" : Paint.isDark(page.c) ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0.06, 0.09, 0.16, 0.13)
        // The key's edge
        Rectangle {
            visible: !cap.down && !page.c.mono
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 1 }
            height: 2; radius: parent.radius
            color: Qt.rgba(0, 0, 0, 0.10)
        }
        Text { id: capText; anchors.centerIn: parent; text: cap.label
               color: cap.down ? (page.c.mono ? page.c.bg : "#FFFFFF") : (page.c.mono || cap.st === "gray" || cap.st === "unix" ? "#000000" : page.c.text)
               font.family: page.t.font; font.pixelSize: Theme.fs(cap.fontPx); font.weight: Font.DemiBold }
    }

    // ---- a sub-page ------------------------------------------------------------------
    Loader {
        id: sub
        width: parent.width
        active: page.view !== ""
        visible: active
        source: page.view ? page.views[page.view] : ""
        onLoaded: { item.host = page.host; item.page = page }
    }

    // ---- the page itself -------------------------------------------------------------
    Column {
        id: home
        visible: page.view === ""
        width: parent.width
        spacing: 14

        // What was here before: the sizes and looks below, in short
        Rectangle {
            width: parent.width
            height: chips.implicitHeight + 20
            radius: page.c.radius
            color: page.c.mono ? page.c.bg : page.c.card
            border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
            Flow {
                id: chips
                x: 14; y: 10
                width: parent.width - 28
                spacing: 8
                Text { height: 26; verticalAlignment: Text.AlignVCenter; text: qsTr("ALREADY HERE"); color: page.c.muted
                       font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.5 }
                Repeater {
                    model: [
                        { d: "M5 7V5h14v2 M12 5v14 M9 19h6", label: qsTr("Text size"), v: ({ Small: qsTr("Small"), Default: qsTr("Default"), Large: qsTr("Large"), Larger: qsTr("Larger") })[page.textSize] || page.textSize, to: "sizes" },
                        { d: "M5 3l14 7-6 2-2 6z", label: qsTr("Pointer"), v: page.pointerPx >= 48 ? qsTr("Larger") : page.pointerPx >= 32 ? qsTr("Large") : qsTr("Normal"), to: "sizes" },
                        { d: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20", label: qsTr("Zoom"), v: page.pref("a11y.zoom", true) ? qsTr("Super + wheel") : qsTr("Off"), to: "sizes" },
                        { d: "M12 3a9 9 0 1 0 0 18z M12 3a9 9 0 0 1 0 18", label: qsTr("High contrast"), on: page.pref("a11y.contrast", false) === true, to: "looks" },
                        { d: "M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z", label: qsTr("Invert colours"), on: page.pref("a11y.invert", false) === true, to: "looks" },
                        { d: "M12 3v18 M3 12h18 M9 6l3-3 3 3 M9 18l3 3 3-3 M6 9l-3 3 3 3 M18 9l3 3-3 3", label: qsTr("Reduce motion"), on: page.still, to: "looks" },
                        { d: "M12 3l9 5-9 5-9-5z M3 13l9 5 9-5 M3 17.5l9 5 9-5", label: qsTr("Reduce transparency"), on: page.pref("a11y.solid", false) === true, to: "looks" }]
                    delegate: Rectangle {
                        id: chip
                        required property var modelData
                        readonly property bool lit: modelData.on === true
                        width: chipRow.implicitWidth + 18; height: 26
                        radius: page.c.square ? 0 : 13
                        color: lit ? (page.c.mono ? page.c.text : Paint.alpha(page.c.accent, 0.12)) : (page.c.mono ? page.c.bg : page.c.segBg)
                        border.width: page.c.mono || chipMouse.containsMouse ? 1 : 0
                        border.color: page.c.mono ? page.c.text : page.c.accent
                        Row {
                            id: chipRow
                            anchors.centerIn: parent
                            spacing: 6
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; path: chip.modelData.d
                                       color: chip.lit ? (page.c.mono ? page.c.bg : page.c.accent) : page.c.text }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: chip.modelData.label
                                   color: chip.lit && page.c.mono ? page.c.bg : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                            Text { anchors.verticalCenter: parent.verticalCenter; visible: text !== ""
                                   text: chip.modelData.v !== undefined ? chip.modelData.v : (chip.lit ? qsTr("On") : "")
                                   color: chip.lit && page.c.mono ? page.c.bg : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: if (page.host) page.host.scrollToItem(chip.modelData.to === "looks" ? looksGrid : sizesHero) }
                        Accessible.role: Accessible.Button
                        Accessible.name: chip.modelData.label + (chip.modelData.v ? ", " + chip.modelData.v : chip.lit ? ", " + qsTr("on") : ", " + qsTr("off"))
                        Accessible.onPressAction: chipMouse.clicked(null)
                    }
                }
            }
        }

        // The four new parts
        Grid {
            width: parent.width
            columns: 2
            spacing: 12
            Repeater {
                model: [
                    { kind: "reader", hue: "#7C3AED", d: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9a4 4 0 0 1 0 6 M18.5 6.5a8 8 0 0 1 0 11",
                      title: qsTr("Screen reader"), sub: qsTr("Orca reads what has the focus; Zirah draws its settings. Super+Alt+S turns it on anywhere."), to: "reader" },
                    { kind: "osk", hue: "#2563EB", d: "M3 6h18v12H3z M7 10h.01 M11 10h.01 M15 10h.01 M7 14h10",
                      title: qsTr("On-screen keyboard"), sub: qsTr("Shows when you tap a text box on a touch screen, or always. Every language you type."), to: "keyboard" },
                    { kind: "keys", hue: "#D97706", d: "M12 4l8 8h-4.5v7h-7v-7H4z",
                      title: qsTr("Sticky, slow and bounce keys"), sub: qsTr("One key at a time, only held keys, no doubled presses. Shift five times turns sticky keys on."), to: "keys" },
                    { kind: "hearing", hue: "#0D9488", d: "M3 6h18v12H3z M10.5 10.2a2.5 2.5 0 1 0 0 3.6 M17 10.2a2.5 2.5 0 1 0 0 3.6",
                      title: qsTr("Captions and visual alerts"), sub: qsTr("Words for any sound, worked out on this computer, and a flash when something beeps."), to: "hearing" }]
                delegate: PageHero {
                    id: part
                    required property var modelData
                    readonly property string kind: modelData.kind
                    readonly property var hu: Paint.hue(modelData.hue, page.t, page.c)
                    readonly property bool on: kind === "reader" ? page.readerOn : kind === "osk" ? page.oskOn : kind === "keys" ? page.keysOn : page.hearingOn
                    width: (parent.width - 12) / 2
                    hue: modelData.hue
                    padding: 14
                    Column {
                        width: parent.width
                        spacing: 10
                        // Its name, "New" and the switch
                        Item {
                            width: parent.width; height: 30
                            Rectangle {
                                id: box
                                width: 30; height: 30
                                radius: page.c.square ? 0 : 8
                                color: page.c.mono ? page.c.bg : part.hu.soft
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                PathIcon { anchors.centerIn: parent; size: 17; path: part.modelData.d; color: page.c.mono ? page.c.text : part.hu.ink }
                            }
                            Text {
                                id: partTitle
                                anchors { left: box.right; leftMargin: 10; verticalCenter: parent.verticalCenter }
                                width: Math.min(implicitWidth, parent.width - box.width - 10 - newPill.width - 8 - partSwitch.width - 10)
                                elide: Text.ElideRight
                                text: part.modelData.title; color: page.c.text
                                font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading
                            }
                            Rectangle {
                                id: newPill
                                anchors { left: partTitle.right; leftMargin: 8; verticalCenter: parent.verticalCenter }
                                width: newText.implicitWidth + 14; height: 18
                                radius: page.c.square ? 0 : 9
                                color: page.c.mono ? page.c.bg : part.hu.soft
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                Text { id: newText; anchors.centerIn: parent; text: qsTr("New"); color: page.c.mono ? page.c.text : part.hu.ink
                                       font.family: page.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold }
                            }
                            Toggle {
                                id: partSwitch
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                name: part.modelData.title
                                checked: part.on
                                onToggled: (want) => page.turn(part.kind, want)
                            }
                        }
                        // Its live picture
                        Rectangle {
                            width: parent.width; height: 104
                            radius: page.c.square ? 0 : 8
                            clip: true
                            color: page.c.mono ? page.c.bg : Paint.isDark(page.c) ? Qt.rgba(0, 0, 0, 0.25)
                                   : (page.t.style === "unix" || page.t.style === "gray") ? page.c.segBg : Qt.rgba(1, 1, 1, 0.65)
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            Accessible.ignored: true

                            // The reader: what it says, and its voice
                            Row {
                                visible: part.kind === "reader"
                                anchors.centerIn: parent
                                spacing: 10
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: sayText.implicitWidth + 28; height: sayText.implicitHeight + 20
                                    radius: page.c.square ? 0 : 10
                                    color: page.c.mono ? page.c.text : part.modelData.hue
                                    Text { id: sayText; anchors.centerIn: parent; text: qsTr("“Open Mail, button”"); color: page.c.mono ? page.c.bg : "#FFFFFF"
                                           font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                                }
                                Row {
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 2
                                    Repeater {
                                        model: [10, 18, 28, 36, 24, 32, 16, 26, 12, 8]
                                        delegate: Rectangle {
                                            id: bar
                                            required property int modelData
                                            required property int index
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 4; height: modelData; radius: 2
                                            color: page.c.mono ? page.c.text : part.hu.mid
                                            // Talking while the reader is on
                                            SequentialAnimation on height {
                                                running: part.kind === "reader" && part.on && !page.still
                                                loops: Animation.Infinite
                                                NumberAnimation { to: Math.max(6, bar.modelData * 0.45); duration: 260 + bar.index * 37 }
                                                NumberAnimation { to: bar.modelData; duration: 300 + bar.index * 23 }
                                            }
                                        }
                                    }
                                }
                            }
                            // The on-screen keyboard: rows of keys, one pressed
                            Column {
                                visible: part.kind === "osk"
                                anchors.centerIn: parent
                                spacing: 4
                                Repeater {
                                    model: [10, 9, 8, -1]
                                    delegate: Row {
                                        id: keyRow
                                        required property int modelData
                                        required property int index
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        spacing: 4
                                        Repeater {
                                            model: keyRow.modelData < 0 ? 1 : keyRow.modelData
                                            delegate: Rectangle {
                                                required property int index
                                                readonly property bool hot: keyRow.index === 1 && index === oskTick.hot
                                                width: keyRow.modelData < 0 ? 120 : 18; height: 17
                                                radius: page.c.square ? 0 : 3
                                                color: hot ? (page.c.mono ? page.c.text : page.c.accent)
                                                           : (page.c.mono ? page.c.bg : Paint.isDark(page.c) ? Qt.rgba(1, 1, 1, 0.10) : "#FFFFFF")
                                                border.width: 1
                                                border.color: page.c.mono ? page.c.text : Paint.isDark(page.c) ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0.06, 0.09, 0.16, 0.13)
                                            }
                                        }
                                    }
                                }
                                // Keys pressed one after another while it's on
                                Timer {
                                    id: oskTick
                                    property int hot: 4
                                    interval: 700; repeat: true
                                    running: part.kind === "osk" && part.on && !page.still
                                    onTriggered: hot = [4, 2, 6, 1, 7, 3][(([4, 2, 6, 1, 7, 3].indexOf(hot)) + 1) % 6]
                                }
                            }
                            // Sticky keys: Shift, let go, then a → A
                            Row {
                                visible: part.kind === "keys"
                                anchors.centerIn: parent
                                spacing: 10
                                Cap { anchors.verticalCenter: parent.verticalCenter; label: "⇧ " + qsTr("Shift"); down: true; fontPx: 13 }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("then"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                                Cap { anchors.verticalCenter: parent.verticalCenter; label: "a"; fontPx: 15 }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: "→"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(16) }
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 40; height: 40
                                    radius: page.c.square ? 0 : 8
                                    color: page.c.mono ? page.c.bg : Paint.hue("#D97706", page.t, page.c).soft
                                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                    Text { anchors.centerIn: parent; text: "A"; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold }
                                }
                            }
                            // Captions over a call, and a flash
                            Row {
                                visible: part.kind === "hearing"
                                anchors.centerIn: parent
                                spacing: 10
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Math.min(300, part.width - 110); height: capLine.implicitHeight + 16
                                    radius: page.c.square ? 0 : 8
                                    color: page.c.mono ? "#000000" : "#111827"
                                    Text {
                                        id: capLine
                                        x: 12; anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 24
                                        elide: Text.ElideRight
                                        textFormat: Text.StyledText
                                        text: "<b><font color=\"" + (page.c.mono ? "#FFFFFF" : "#5EEAD4") + "\">" + qsTr("Sam:") + "</font></b> " + qsTr("…move the review to Thursday")
                                        color: "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(13)
                                    }
                                }
                                Rectangle {
                                    id: flashBox
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 40; height: 40
                                    radius: page.c.square ? 0 : 8
                                    color: page.c.mono ? page.c.text : "#FDE68A"
                                    PathIcon { anchors.centerIn: parent; size: 20; path: "M13 2L4 14h7l-1 8 9-12h-7z"; color: page.c.mono ? page.c.bg : "#92400E" }
                                    SequentialAnimation on opacity {
                                        running: part.kind === "hearing" && part.on && !page.still
                                        loops: Animation.Infinite
                                        PauseAnimation { duration: 1600 }
                                        NumberAnimation { to: 0.35; duration: 120 }
                                        NumberAnimation { to: 1; duration: 220 }
                                    }
                                }
                            }
                        }
                        // What it does, and the way to its page
                        Item {
                            width: parent.width; height: Math.max(subText.implicitHeight, setUp.implicitHeight)
                            Text {
                                id: subText
                                width: parent.width - setUp.width - 12
                                wrapMode: Text.Wrap
                                text: part.modelData.sub; color: page.c.muted
                                font.family: page.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.1
                            }
                            Text {
                                id: setUp
                                anchors { right: parent.right; bottom: parent.bottom }
                                text: qsTr("Set up ›")
                                color: page.c.mono ? page.c.text : page.c.accent
                                font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                font.underline: page.c.mono && setUpMouse.containsMouse
                                MouseArea { id: setUpMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: page.go(part.modelData.to) }
                                Accessible.role: Accessible.Link
                                Accessible.name: qsTr("Set up %1").arg(part.modelData.title)
                                Accessible.onPressAction: page.go(part.modelData.to)
                            }
                        }
                    }
                }
            }
        }

        // ---- Preview and sizes ---------------------------------------------------
        PageHero {
            id: sizesHero
            width: parent.width
            hue: "#3B82F6"
            padding: 16
            Row {
                width: parent.width
                spacing: 18
                Column {
                    width: 280
                    spacing: 6
                    Text { text: qsTr("PREVIEW"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                    // A window at the sizes chosen
                    Rectangle {
                        width: parent.width; height: 206
                        radius: page.c.square ? 0 : 8
                        color: "#FFFFFF"
                        border.width: 1; border.color: page.c.mono ? page.c.text : Qt.rgba(0.06, 0.09, 0.16, 0.1)
                        clip: true
                        Accessible.role: Accessible.Graphic
                        Accessible.name: qsTr("Preview at the chosen text and pointer sizes")
                        Rectangle {
                            width: parent.width; height: 18; color: page.c.mono ? "#FFFFFF" : "#F1F5F9"
                            Row { x: 8; anchors.verticalCenter: parent.verticalCenter; spacing: 4
                                  Repeater { model: 3; delegate: Rectangle { width: 7; height: 7; radius: 4; color: page.c.mono ? "#000000" : "#CBD5E1" } } }
                        }
                        Column {
                            x: 14; y: 30
                            width: parent.width - 28
                            spacing: 8
                            Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Good evening, Alex"); color: "#0F172A"; font.family: page.t.font; font.pixelSize: Math.round(16 * page.textScale); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                                   text: qsTr("Three new messages, and a reminder for tomorrow morning."); color: page.c.mono ? "#000000" : "#475569"; font.family: page.t.font; font.pixelSize: Math.round(13 * page.textScale) }
                            Rectangle {
                                width: openText.implicitWidth + 24; height: Math.round(28 * page.textScale)
                                radius: page.c.square ? 0 : 6
                                color: page.c.mono ? "#000000" : page.c.accent
                                Text { id: openText; anchors.centerIn: parent; text: qsTr("Open Mail"); color: "#FFFFFF"; font.family: page.t.font; font.pixelSize: Math.round(12.5 * page.textScale); font.weight: Font.DemiBold }
                            }
                        }
                        Pointer { x: 128; y: 150; px: page.pointerPx * 0.62 }
                    }
                }
                Column {
                    width: parent.width - 280 - 18
                    spacing: 10
                    Row {
                        spacing: 8
                        Text { id: sizeTitle; text: qsTr("Text size"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        Text { anchors.baseline: sizeTitle.baseline; text: qsTr("Zirah and its apps"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Row {
                        width: parent.width
                        spacing: 8
                        Repeater {
                            model: [{ v: "Small", label: qsTr("Small"), px: 13 }, { v: "Default", label: qsTr("Default"), px: 16 },
                                    { v: "Large", label: qsTr("Large"), px: 20 }, { v: "Larger", label: qsTr("Larger"), px: 25 }]
                            delegate: Choice {
                                required property var modelData
                                width: (parent.width - 24) / 4; height: 64
                                on: page.textSize === modelData.v
                                name: modelData.label
                                onPicked: ControlPanel.setTextSize(modelData.v)
                                Text { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 24; text: "Aa"
                                       color: parent.on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.text; font.family: page.t.font; font.pixelSize: modelData.px; font.weight: Font.DemiBold }
                                Text { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 7; text: modelData.label
                                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: parent.on ? Font.DemiBold : Font.Normal }
                            }
                        }
                    }
                    Row {
                        width: parent.width
                        spacing: 14
                        Column {
                            width: (parent.width - 14) * 0.48
                            spacing: 8
                            Text { text: qsTr("Pointer"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                            Row {
                                width: parent.width
                                spacing: 8
                                Repeater {
                                    model: [{ v: 24, label: qsTr("Normal"), px: 18 }, { v: 32, label: qsTr("Large"), px: 24 }, { v: 48, label: qsTr("Larger"), px: 31 }]
                                    delegate: Choice {
                                        required property var modelData
                                        width: (parent.width - 16) / 3; height: 52
                                        on: page.pointerPx === modelData.v
                                        name: qsTr("%1 pointer").arg(modelData.label)
                                        tip: name
                                        onPicked: Input.set("cursorSize", modelData.v)
                                        Pointer { anchors.centerIn: parent; px: modelData.px }
                                    }
                                }
                            }
                        }
                        Rectangle {
                            width: (parent.width - 14) * 0.52; height: Math.max(82, zoomColumn.implicitHeight + 20)
                            radius: page.c.itemRadius
                            color: page.c.mono ? page.c.bg : page.c.card
                            border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                            Column {
                                id: zoomColumn
                                x: 12; y: 10
                                width: parent.width - 24
                                spacing: 8
                                Item {
                                    width: parent.width; height: 24
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: "⌕  " + qsTr("Zoom"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                                    Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Zoom"); checked: page.pref("a11y.zoom", true); onToggled: (on) => page.set("a11y.zoom", on) }
                                }
                                // Wraps on a narrow window (it ran past the card's edge)
                                Flow {
                                    width: parent.width
                                    spacing: 6
                                    Text { height: 20; verticalAlignment: Text.AlignVCenter; text: qsTr("Hold"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                                    Rectangle {
                                        width: keyText.implicitWidth + 12; height: 20; radius: page.c.square ? 0 : 4
                                        color: page.c.mono ? page.c.bg : "#FFFFFF"; border.width: 1; border.color: page.c.mono ? page.c.text : Qt.rgba(0.06, 0.09, 0.16, 0.2)
                                        Text { id: keyText; anchors.centerIn: parent; text: qsTr("Super"); color: page.c.mono ? page.c.text : "#0F172A"; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                                    }
                                    Text { width: Math.min(implicitWidth, parent.width); height: Math.max(20, implicitHeight); wrapMode: Text.Wrap; verticalAlignment: Text.AlignVCenter; text: qsTr("and turn the mouse wheel, anywhere"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                                }
                            }
                        }
                    }
                }
            }
        }

        // ---- Four looks, each shown ---------------------------------------------
        Grid {
            id: looksGrid
            width: parent.width
            columns: 4
            spacing: 10
            Repeater {
                model: [
                    { key: "a11y.contrast", name: qsTr("High contrast"), sub: qsTr("Black and white with clear outlines; off brings your look back"), kind: "contrast" },
                    { key: "a11y.invert", name: qsTr("Invert colours"), sub: qsTr("Also Super+Ctrl+I, at any time"), kind: "invert" },
                    { key: "reduceMotion", name: qsTr("Reduce motion"), sub: qsTr("No zooming windows or sliding panels"), kind: "motion" },
                    { key: "a11y.solid", name: qsTr("Reduce transparency"), sub: qsTr("Solid panels and windows instead of glass"), kind: "solid" }]
                delegate: Card {
                    id: look
                    required property var modelData
                    readonly property bool on: modelData.key === "reduceMotion" ? Appearance.reduceMotion === true : page.pref(modelData.key, false) === true
                    width: (parent.width - 30) / 4
                    padding: 10
                    spacing: 8
                    // The picture: what it does
                    Rectangle {
                        width: parent.width; height: 84
                        radius: page.c.square ? 0 : 6
                        clip: true
                        readonly property string kind: look.modelData.kind
                        color: kind === "contrast" ? "#FFFFFF" : kind === "invert" ? "#1C140A" : page.hue.wash
                        border.width: 1; border.color: page.c.mono ? page.c.text : page.c.divider
                        // Behind the glass: two colours
                        Rectangle { visible: parent.kind === "solid"; x: 8; y: 6; width: 50; height: 50; radius: 25; color: page.c.mono ? page.c.text : page.hue.mid }
                        Rectangle { visible: parent.kind === "solid"; x: 52; y: 30; width: 58; height: 58; radius: 29; color: page.c.mono ? page.c.text : "#A78BFA" }
                        // Motion: the window's trail, stopped
                        Rectangle { visible: parent.kind === "motion"; x: 12; y: 26; width: 70; height: 44; radius: 3; color: "#FFFFFF"; opacity: 0.25 }
                        Rectangle { visible: parent.kind === "motion"; x: 28; y: 20; width: 86; height: 50; radius: 3; color: "#FFFFFF"; opacity: 0.45 }
                        Rectangle {
                            x: parent.kind === "motion" ? 52 : (parent.width - width) / 2; y: 14
                            width: parent.kind === "motion" ? 104 : Math.min(120, parent.width - 30); height: 56
                            radius: page.c.square ? 0 : 3
                            color: parent.kind === "invert" ? "#000000" : "#FFFFFF"
                            border.width: parent.kind === "contrast" ? 2 : 1
                            border.color: parent.kind === "contrast" ? "#000000" : parent.kind === "invert" ? "#3A3A3A" : page.c.mono ? page.c.text : Qt.rgba(0.06, 0.09, 0.16, 0.12)
                            Rectangle { width: parent.width; height: 9; color: parent.parent.kind === "contrast" ? "#000000" : parent.parent.kind === "invert" ? "#262626" : page.c.mono ? page.c.text : "#E2E8F0" }
                            Column {
                                x: 7; y: 16; spacing: 5
                                Repeater {
                                    model: [0.62, 0.8, 0.5]
                                    delegate: Rectangle {
                                        required property real modelData
                                        required property int index
                                        readonly property string kind: look.modelData.kind
                                        width: 96 * modelData; height: 4; radius: 2
                                        color: kind === "contrast" ? "#000000" : kind === "invert" ? (index === 0 ? "#E5E5E5" : "#737373") : page.c.mono ? page.c.text : (index === 0 ? "#94A3B8" : "#CBD5E1")
                                    }
                                }
                            }
                        }
                    }
                    Text { width: parent.width; elide: Text.ElideRight; text: look.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Item {
                        width: parent.width; height: Math.max(subText.implicitHeight, 22)
                        Text { id: subText; width: parent.width - 52; wrapMode: Text.Wrap; text: look.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        Toggle {
                            anchors.right: parent.right
                            name: look.modelData.name
                            checked: look.on
                            onToggled: (on) => look.modelData.key === "reduceMotion" ? ControlPanel.setReduceMotion(on) : page.set(look.modelData.key, on)
                        }
                    }
                }
            }
        }

    }
}
