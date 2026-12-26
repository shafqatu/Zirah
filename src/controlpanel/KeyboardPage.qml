import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Keyboard & Mouse (the canvas board "Users, Power & Battery,
// Keyboard & Mouse"): your keyboard drawn with the layout's own letters, the
// keys that switch layouts lit and the Num Lock light; key repeat drawn as
// what a held key types; the mouse and the touchpad, each drawn with what
// its settings do; a Mac keyboard's keys and top row (MacKeyboardCard) and
// trackpad gestures (GesturesCard) while one is there; and the desktop's
// shortcuts. Each person's own; the shell applies them to Wayfire the moment
// they change. --page input/mac, input/gestures and input/shortcuts open at
// that part; "input/@600" opens scrolled down that far (pictures).
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#64748B"
    readonly property var hue: Paint.hue(hueColor, t, c)
    property bool showShortcuts: false
    property string waiting: ""        // the shortcut waiting for new keys
    property string keyError: ""
    readonly property var layouts: Input.layouts
    readonly property string firstCode: layouts.length ? layouts[0].code : "us"

    // The letter keys of the layouts Zirah can draw (the three rows from Q,
    // A and Z); others show their keys blank
    readonly property var letterRows: {
        const qwerty = ["QWERTYUIOP[]", "ASDFGHJKL;'", "ZXCVBNM,./"]
        const qwertz = ["QWERTZUIOPÜ+", "ASDFGHJKLÖÄ", "YXCVBNM,.-"]
        const nordic = (a, b) => ["QWERTYUIOPÅ¨", "ASDFGHJKL" + a + b, "ZXCVBNM,.-"]
        return {
            us: qwerty, gb: qwerty, ie: qwerty, au: qwerty, nl: qwerty, pl: qwerty, ro: qwerty, cn: qwerty, jp: qwerty,
            de: qwertz, at: qwertz, ch: ["QWERTZUIOPÜ¨", "ASDFGHJKLÖÄ", "YXCVBNM,.-"],
            fr: ["AZERTYUIOP^$", "QSDFGHJKLMÙ", "WXCVBN,;:!"], be: ["AZERTYUIOP^$", "QSDFGHJKLMÙ", "WXCVBN,;:="],
            es: ["QWERTYUIOP`+", "ASDFGHJKLÑ´", "ZXCVBNM,.-"], latam: ["QWERTYUIOP´+", "ASDFGHJKLÑ{", "ZXCVBNM,.-"],
            it: ["QWERTYUIOPÈ+", "ASDFGHJKLÒÀ", "ZXCVBNM,.-"], pt: ["QWERTYUIOP+´", "ASDFGHJKLÇº", "ZXCVBNM,.-"],
            br: ["QWERTYUIOP´[", "ASDFGHJKLÇ~", "ZXCVBNM,.;"],
            se: nordic("Ö", "Ä"), fi: nordic("Ö", "Ä"), no: nordic("Ø", "Æ"), dk: nordic("Æ", "Ø"),
            ee: ["QWERTYUIOPÜÕ", "ASDFGHJKLÖÄ", "ZXCVBNM,.-"], tr: ["QWERTYUIOPĞÜ", "ASDFGHJKLŞİ", "ZXCVBNMÖÇ."],
            cz: ["QWERTZUIOPÚ)", "ASDFGHJKLŮ§", "YXCVBNM,.-"], sk: ["QWERTZUIOPÚÄ", "ASDFGHJKLÔ§", "YXCVBNM,.-"],
            hu: ["QWERTZUIOPŐÚ", "ASDFGHJKLÉÁ", "YXCVBNM,.-"], hr: ["QWERTZUIOPŠĐ", "ASDFGHJKLČĆ", "YXCVBNM,.-"],
            si: ["QWERTZUIOPŠĐ", "ASDFGHJKLČĆ", "YXCVBNM,.-"],
            ru: ["ЙЦУКЕНГШЩЗХЪ", "ФЫВАПРОЛДЖЭ", "ЯЧСМИТЬБЮ."], ua: ["ЙЦУКЕНГШЩЗХЇ", "ФІВАПРОЛДЖЄ", "ЯЧСМИТЬБЮ."],
            by: ["ЙЦУКЕНГШЎЗХ'", "ФЫВАПРОЛДЖЭ", "ЯЧСМІТЬБЮ."], gr: [";ςΕΡΤΥΘΙΟΠ[]", "ΑΣΔΦΓΗΞΚΛ΄'", "ΖΧΨΩΒΝΜ,./"],
            il: ["/'קראטוןםפ][", "שדגכעיחלךף,", "זסבהנמצתץ."]
        }
    }
    readonly property var rows: letterRows[firstCode] || null

    function stopWaiting() {
        if (waiting !== "") Input.waitForKeys(false)
        waiting = ""
    }
    Component.onDestruction: if (waiting !== "") Input.waitForKeys(false)

    // A part of the page to show first (Control Panel's --page input/mac…)
    function showPart(part) {
        if (part === "shortcuts") { showShortcuts = true; return }
        showShortcuts = false
        partTimer.part = part
        partTimer.restart()          // once the cards have their places
    }
    onHostChanged: if (host && host.subPage) showPart(host.subPage)
    Connections {
        target: ControlPanel
        function onPageRequested(p) { if (p.startsWith("input/") && p !== "input/typing") page.showPart(p.slice(6)) }
    }
    Timer {
        id: partTimer
        property string part: ""
        interval: 250
        onTriggered: {
            if (!page.host) return
            const down = part.match(/^@(\d+)$/)
            if (down) {
                let p = page.parent
                while (p && p.contentY === undefined) p = p.parent
                if (p) p.contentY = Math.max(0, Math.min(p.contentHeight - p.height, parseInt(down[1])))
            } else if (part === "mac" && macCard.visible) page.host.scrollToItem(macCard)
            else if (part === "gestures" && gesturesCard.visible) page.host.scrollToItem(gesturesCard)
        }
    }

    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: page.c.divider }
    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component LinkText: Text {
        id: lt
        signal clicked()
        color: page.c.accent
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
        font.underline: page.c.mono || ltMouse.containsMouse
        Accessible.role: Accessible.Button
        Accessible.name: text
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }
    component CardTitle: Text { color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; bottomPadding: 6 }
    // A row: a name and a small explanation on the left, a control on the right
    component Row2: Item {
        id: r2
        property string title
        property string sub
        property bool line: true
        default property alias control: slot.data
        width: parent ? parent.width : 0
        height: Math.max(r2Col.implicitHeight, slot.childrenRect.height) + 18
        Line { visible: r2.line }
        Column {
            id: r2Col
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - slot.childrenRect.width - 16
            spacing: 1
            Text { width: parent.width; text: r2.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
            Text { visible: r2.sub !== ""; width: parent.width; wrapMode: Text.Wrap; text: r2.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Item { id: slot; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; width: childrenRect.width; height: childrenRect.height }
    }
    component Cap: Rectangle {
        property alias text: capText.text
        width: Math.max(24, capText.implicitWidth + 12); height: 22
        radius: page.c.square ? 0 : 5
        color: page.c.mono ? "#FFFFFF" : page.c.card
        border.width: 1; border.color: page.c.mono ? page.c.text : Qt.alpha(page.c.text, 0.2)
        Rectangle { visible: !page.c.mono && !page.c.square; anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Qt.alpha(page.c.text, 0.2) }
        Text { id: capText; anchors.centerIn: parent; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium }
    }
    component Tick: Rectangle {
        property bool on
        width: 16; height: 16; radius: page.c.square ? 0 : 8
        color: on ? (page.c.mono ? page.c.text : page.c.accent) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: on ? 0 : 1.5; border.color: page.c.mono ? page.c.text : Paint.alpha(page.c.text, 0.35)
        Text { anchors.centerIn: parent; visible: parent.on; text: "✓"; color: page.c.mono ? page.c.bg : page.t.onAccent; font.pixelSize: 10; font.bold: true }
    }
    // A picture to choose, with a ring when chosen
    component Choice: Rectangle {
        id: choice
        property bool on
        property string name
        property string tip: ""      // when it shows only a picture (the pointers): what it is
        signal picked()
        radius: page.c.itemRadius
        color: on ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, page.t.dark ? 0.16 : 0.07))
                  : choiceMouse.containsMouse ? Paint.mix(page.c.mono ? page.c.bg : page.c.card, page.c.text, 0.04) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: on ? 2 : 1
        border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.cardBorder
        activeFocusOnTab: true
        Keys.onReturnPressed: picked()
        Keys.onSpacePressed: picked()
        MouseArea { id: choiceMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: choice.picked() }
        HoverTip { target: choice; hovered: choiceMouse.containsMouse; text: choice.tip }
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.checked: on
    }
    // A key of the drawn keyboard
    component Key: Rectangle {
        id: key
        property real units: 1
        property string label: ""
        property bool small: false
        property bool lit: false
        property bool bump: false
        width: kb.u * units - kb.gap; height: kb.u - kb.gap
        radius: page.c.square ? 0 : Math.max(2, kb.u * 0.12)
        color: lit ? (page.c.mono ? "#000000" : Paint.mix(page.c.accent, kb.fill, page.t.dark ? 0.55 : 0.78)) : kb.fill
        border.width: page.c.mono ? 1 : 0; border.color: "#000000"
        Rectangle { visible: !page.c.mono; anchors.bottom: parent.bottom; width: parent.width; height: 2; radius: parent.radius; color: kb.edge; opacity: 0.55 }
        Text {
            anchors.centerIn: parent; anchors.verticalCenterOffset: -1
            width: parent.width - 4; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
            text: key.label
            color: key.lit ? (page.c.mono ? "#FFFFFF" : page.c.accent) : kb.ink
            font.family: page.t.font; font.pixelSize: key.small ? Math.max(7, kb.u * 0.24) : Math.max(9, kb.u * 0.4)
            font.weight: key.lit ? Font.Bold : Font.Medium
        }
        Rectangle { visible: key.bump; anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                    width: parent.width * 0.3; height: 2; radius: 1; color: kb.ink; opacity: 0.5 }
    }
    // A mouse, from above, its primary button lit
    component MouseShape: Item {
        id: ms
        property bool upright: true      // (its left button is on the left)
        property bool rightPrimary: false
        property real k: 1
        width: 44 * k; height: 66 * k
        Rectangle {
            anchors.fill: parent
            radius: width / 2      // a drawing of a mouse: round in every theme
            color: page.c.mono ? page.c.bg : page.t.dark ? "#3F3F46" : "#FFFFFF"
            border.width: 1.5; border.color: page.c.mono ? page.c.text : page.t.dark ? "#18181B" : "#94A3B8"
        }
        // The primary button: the top-left or top-right quarter
        Rectangle {
            x: ms.rightPrimary ? ms.width / 2 + 1 : 3; y: 3
            width: ms.width / 2 - 4; height: ms.height * 0.4
            radius: width * 0.8
            color: page.c.mono ? page.c.text : page.c.accent
            opacity: page.c.mono ? 1 : 0.85
        }
        Rectangle { x: ms.width / 2 - 0.5; y: 3; width: 1; height: ms.height * 0.42; color: page.c.mono ? page.c.text : page.t.dark ? "#18181B" : "#94A3B8" }
        Rectangle { x: ms.width / 2 - 3 * ms.k; y: 10 * ms.k; width: 6 * ms.k; height: 11 * ms.k; radius: page.c.square ? 0 : 3 * ms.k
                    color: page.c.mono ? page.c.bg : page.t.dark ? "#52525B" : "#CBD5E1"; border.width: 1; border.color: page.c.mono ? page.c.text : "transparent" }
        Rectangle { x: 3; y: ms.height * 0.43 + 3; width: ms.width - 6; height: 1; color: page.c.mono ? page.c.text : page.t.dark ? "#18181B" : "#CBD5E1" }
    }

    // Keyboard & Mouse, or Typing (clipboard history and emoji: KeyTypingPage.qml)
    KeyTabs { host: page.host; current: "keyboard" }

    // ================= Keyboard & Mouse =================
    Column {
        visible: !page.showShortcuts
        width: parent.width
        spacing: 14

        // ---- Your keyboard, drawn ----
        PageHero {
            width: parent.width
            hue: page.hueColor
            padding: 18
            Column {
                width: parent.width
                spacing: 14
                Item {
                    width: parent.width; height: kbHead.implicitHeight
                    Column {
                        id: kbHead
                        width: parent.width - shortcutsLink.width - 20
                        spacing: 2
                        Text { text: qsTr("KEYBOARD"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                        Text { width: parent.width; elide: Text.ElideRight; text: page.layouts.length ? page.layouts[0].name : qsTr("English (US)")
                               color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                        Small { width: parent.width; text: qsTr("Changes apply at once.") }
                    }
                    LinkText { id: shortcutsLink; anchors.right: parent.right; anchors.top: parent.top; text: qsTr("Shortcuts…"); onClicked: page.showShortcuts = true }
                }
                Row {
                    width: parent.width
                    spacing: 18
                    // The keyboard: 15 units across, five rows
                    Rectangle {
                        id: kb
                        property bool upright: true      // (as the real one, in every language)
                        width: Math.round(parent.width * 0.68)
                        readonly property real u: (width - 16) / 15
                        readonly property real gap: Math.max(2, Math.round(u * 0.1))
                        readonly property color fill: page.c.mono ? "#FFFFFF" : page.t.bevel ? page.c.sBg : page.t.dark ? "#3F3F46" : "#FFFFFF"
                        readonly property color edge: page.c.mono ? "#000000" : page.t.bevel ? page.t.bevelDark : page.t.dark ? "#18181B" : "#94A3B8"
                        readonly property color ink: page.c.mono ? "#000000" : page.t.bevel ? page.c.text : page.t.dark ? "#F4F4F5" : "#1E293B"
                        readonly property bool switching: page.layouts.length > 1
                        height: Math.round(u * 5 + 16)
                        radius: page.c.square ? 0 : 10
                        color: page.c.mono ? "#FFFFFF" : page.t.bevel ? Paint.mix(page.t.bevelDark, "#FFFFFF", 0.25) : page.t.dark ? "#09090B" : "#475569"
                        border.width: page.c.mono ? 2 : 0; border.color: "#000000"
                        Accessible.role: Accessible.Graphic
                        Accessible.name: page.rows ? qsTr("The keyboard with the %1 layout").arg(page.layouts.length ? page.layouts[0].name : "") : qsTr("The keyboard")
                        Column {
                            x: 8 + kb.gap / 2; y: 8 + kb.gap / 2
                            spacing: kb.gap
                            Row {
                                spacing: kb.gap
                                Key { label: "`"; small: true }
                                Repeater { model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0"]; delegate: Key { required property string modelData; label: modelData } }
                                Key { label: "" }
                                Key { label: "" }
                                Key { units: 2; label: "⌫"; small: true }
                            }
                            Row {
                                spacing: kb.gap
                                Key { units: 1.5; label: qsTr("Tab"); small: true }
                                Repeater { model: 12; delegate: Key { required property int index; label: page.rows ? (page.rows[0][index] || "") : "" } }
                                Key { units: 1.5; label: "" }
                            }
                            Row {
                                spacing: kb.gap
                                Key { units: 1.75; label: qsTr("Caps"); small: true }
                                Repeater { model: 11; delegate: Key { required property int index; label: page.rows ? (page.rows[1][index] || "") : ""; bump: index === 3 || index === 6 } }
                                Key { units: 2.25; label: qsTr("Enter"); small: true }
                            }
                            Row {
                                spacing: kb.gap
                                Key { units: 2.25; label: qsTr("Shift"); small: true; lit: kb.switching }
                                Repeater { model: 10; delegate: Key { required property int index; label: page.rows ? (page.rows[2][index] || "") : "" } }
                                Key { units: 2.75; label: qsTr("Shift"); small: true }
                            }
                            Row {
                                spacing: kb.gap
                                Key { units: 1.25; label: qsTr("Ctrl"); small: true }
                                Key { units: 1.25; label: qsTr("Super"); small: true }
                                Key { units: 1.25; label: qsTr("Alt"); small: true; lit: kb.switching }
                                Key { units: 6.25; label: page.firstCode.toUpperCase(); small: true }
                                Key { units: 1.25; label: qsTr("Alt"); small: true }
                                Key { units: 1.25; label: qsTr("Super"); small: true }
                                Key { units: 1.25; label: qsTr("Menu"); small: true }
                                Key { units: 1.25; label: qsTr("Ctrl"); small: true }
                            }
                        }
                    }
                    // The layouts, in the order they switch
                    Column {
                        width: parent.width - kb.width - 18
                        spacing: 8
                        Text { text: qsTr("Layouts"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Repeater {
                            model: page.layouts
                            delegate: Rectangle {
                                id: chip
                                required property var modelData
                                required property int index
                                readonly property bool first: index === 0
                                width: parent.width; height: 34
                                radius: page.c.itemRadius
                                color: first ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, page.t.dark ? 0.18 : 0.08)) : (page.c.mono ? page.c.bg : page.c.card)
                                border.width: first ? 1.5 : 1; border.color: first ? (page.c.mono ? page.c.text : page.c.accent) : page.c.cardBorder
                                Rectangle {
                                    x: 8; anchors.verticalCenter: parent.verticalCenter
                                    width: codeText.implicitWidth + 10; height: 20; radius: page.c.square ? 0 : 4
                                    color: chip.first ? (page.c.mono ? page.c.text : page.c.accent) : (page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.08))
                                    border.width: page.c.mono && !chip.first ? 1 : 0; border.color: page.c.text
                                    Text { id: codeText; anchors.centerIn: parent; text: chip.modelData.code.toUpperCase(); color: chip.first ? (page.c.mono ? page.c.bg : page.t.onAccent) : page.c.muted
                                           font.family: page.t.monoFont; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                                }
                                Text { x: 8 + codeText.implicitWidth + 18; anchors.verticalCenter: parent.verticalCenter
                                       width: parent.width - x - 30; elide: Text.ElideRight
                                       text: chip.modelData.name; color: page.c.text
                                       font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: chip.first ? Font.DemiBold : Font.Medium }
                                Text { visible: page.layouts.length > 1; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                       text: "×"; color: page.c.muted
                                       font.pixelSize: Theme.fs(15)
                                       Accessible.role: Accessible.Button; Accessible.name: qsTr("Remove %1").arg(chip.modelData.name)
                                       MouseArea { id: layoutRemove; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Input.removeLayout(chip.modelData.code) }
                                       HoverTip { target: layoutRemove; hovered: layoutRemove.containsMouse; text: qsTr("Remove") } }
                            }
                        }
                        LinkText {
                            visible: page.layouts.length < 4
                            text: "+  " + qsTr("Add a layout…")
                            Accessible.name: qsTr("Add a layout…")
                            onClicked: page.host.picker.open(qsTr("Keyboard layout"), Input.allLayouts, "", (v) => Input.addLayout(v))
                        }
                        Small {
                            width: parent.width
                            text: page.layouts.length > 1 ? qsTr("Switch with Alt+Shift (lit on the keyboard).")
                                : page.rows ? qsTr("Add another to switch between them with Alt+Shift.")
                                : qsTr("Zirah has no drawing of this layout’s letters yet; the keys type as the layout sets them.")
                        }
                        // The keyboard before anyone logs in: the start-up screen (the
                        // disk's PIN or password) and the login screen, for everyone
                        Rectangle {
                            width: parent.width
                            height: startupCol.implicitHeight + 16
                            radius: page.c.itemRadius
                            color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.04)
                            border.width: 1; border.color: page.c.cardBorder
                            Column {
                                id: startupCol
                                x: 10; y: 8
                                width: parent.width - 20
                                spacing: 3
                                Text {
                                    width: parent.width; wrapMode: Text.Wrap
                                    text: qsTr("At start-up and on the login screen: %1").arg(Input.startupLayoutName)
                                    color: page.c.text
                                    font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                                }
                                LinkText {
                                    visible: page.firstCode !== Input.startupLayout
                                    text: Input.startupBusy ? qsTr("Changing it…")
                                          : qsTr("Use %1 there too…").arg(page.layouts.length ? page.layouts[0].name : page.firstCode)
                                    onClicked: if (!Input.startupBusy) Input.useAtStartup(page.firstCode)
                                }
                                Small {
                                    width: parent.width
                                    visible: Input.startupError !== "" || page.firstCode !== Input.startupLayout
                                    text: Input.startupError !== "" ? Input.startupError
                                                                    : qsTr("For everyone on this computer: the PIN or password typed at start-up uses it. An administrator’s password is asked.")
                                }
                            }
                        }
                        // Num Lock's light, as it starts
                        Row {
                            spacing: 7
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 9; height: 9; radius: page.c.square ? 0 : 4.5
                                color: Input.numLock ? (page.c.mono ? page.c.text : "#22C55E") : (page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.15))
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: Input.numLock ? qsTr("Num Lock on when it starts") : qsTr("Num Lock off when it starts")
                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        // A keyboard with ⌘ keys that isn't Apple's (a Keychron in Mac mode): mark it
                        LinkText {
                            visible: Input.otherKeyboards.length > 0
                            text: qsTr("A keyboard with ⌘ keys…")
                            onClicked: page.host.picker.open(qsTr("Which keyboard has ⌘ Command keys?"),
                                Input.otherKeyboards.map((k) => ({ value: k.name, label: k.name, sub: k.mac ? qsTr("Treated as a Mac keyboard: pick it again to stop") : "" })),
                                "", (v) => Input.setMacKeyboard(v, !Input.otherKeyboards.find((k) => k.name === v).mac))
                        }
                    }
                }
            }
        }

        // ---- A Mac keyboard, while one is plugged in or paired ----
        MacKeyboardCard {
            id: macCard
            visible: Input.macKeyboards.length > 0
            width: parent.width
            host: page.host
        }

        // ---- Typing ----
        Card {
            width: parent.width
            padding: 16
            CardTitle { text: qsTr("Typing") }
            // What a held key types: the first letter, a wait, then repeats
            Item {
                id: repeatPic
                width: parent.width; height: 62
                readonly property real span: 2000      // ms shown
                readonly property real w: width - 40
                readonly property int repeats: Math.max(0, Math.min(120, Math.floor((span - Input.repeatDelay) * Input.repeatRate / 1000)))
                function xAt(ms) { return 20 + w * ms / span }
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("Hold a key: it waits %1 ms, then types it %2 times a second").arg(Input.repeatDelay).arg(Input.repeatRate)
                Rectangle {
                    x: 0; y: 6; width: parent.width; height: 50
                    radius: page.c.itemRadius
                    color: page.c.mono ? page.c.bg : page.hue.wash
                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                }
                // The key, held all along
                Rectangle { x: repeatPic.xAt(0); y: 46; width: repeatPic.w; height: 4; radius: 2; color: page.c.mono ? page.c.text : page.hue.line }
                Text { x: repeatPic.xAt(0); y: 34; text: qsTr("held down"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(9.5) }
                // The first letter
                Rectangle {
                    x: repeatPic.xAt(0) - 1; y: 13; width: 18; height: 18; radius: page.c.square ? 0 : 4
                    color: page.c.mono ? page.c.text : page.c.accent
                    Text { anchors.centerIn: parent; text: "a"; color: page.c.mono ? page.c.bg : page.t.onAccent; font.family: page.t.font; font.pixelSize: 11; font.bold: true }
                }
                // The wait
                Rectangle { x: repeatPic.xAt(0) + 22; y: 21; width: Math.max(0, repeatPic.xAt(Input.repeatDelay) - repeatPic.xAt(0) - 26); height: 1.5; color: page.c.muted; opacity: 0.6 }
                Text {
                    x: (repeatPic.xAt(0) + repeatPic.xAt(Input.repeatDelay)) / 2 - width / 2 + 9; y: 9
                    visible: repeatPic.xAt(Input.repeatDelay) - repeatPic.xAt(0) > 90
                    text: qsTr("waits %1 ms").arg(Input.repeatDelay); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold
                }
                // Then it repeats
                Repeater {
                    model: repeatPic.repeats
                    delegate: Rectangle {
                        required property int index
                        x: repeatPic.xAt(Input.repeatDelay + index * 1000 / Math.max(1, Input.repeatRate)) - 1
                        y: 14; width: 3; height: 16; radius: page.c.square ? 0 : 1.5
                        color: page.c.mono ? page.c.text : page.hue.mid
                    }
                }
                Text { anchors.right: parent.right; anchors.rightMargin: 8; y: 34; text: qsTr("then %1 a second").arg(Input.repeatRate); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(9.5) }
            }
            Item { width: 1; height: 6 }
            Row2 {
                title: qsTr("Repeat delay"); sub: qsTr("How long a key is held before it repeats")
                Row {
                    spacing: 10
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Short"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    ValueSlider { width: 260; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Repeat delay"); from: 150; to: 1000; step: 50
                                  value: Input.repeatDelay; onMoved: (v) => Input.set("repeatDelay", Math.round(v)) }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Long"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            Row2 {
                title: qsTr("Repeat speed")
                Row {
                    spacing: 10
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Slow"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    ValueSlider { width: 260; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Repeat speed"); from: 5; to: 60; step: 5
                                  value: Input.repeatRate; onMoved: (v) => Input.set("repeatRate", Math.round(v)) }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Fast"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            Row2 {
                title: qsTr("Num Lock on when it starts"); sub: qsTr("For the number keys on the right of a full keyboard")
                Toggle { name: qsTr("Num Lock on when it starts"); checked: Input.numLock; onToggled: (on) => Input.set("numLock", on) }
            }
            Item {
                width: parent.width; height: 48
                Line {}
                Field { y: 10; width: parent.width; placeholder: qsTr("Type here to try the keys"); name: qsTr("Try the keyboard") }
            }
        }

        // ---- Mouse and touchpad ----
        Row {
            width: parent.width
            spacing: 14
            Card {
                width: Input.touchpad ? (parent.width - 14) / 2 : parent.width
                padding: 16
                Item {
                    width: parent.width; height: 74
                    CardTitle { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Mouse") }
                    MouseShape { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; rightPrimary: Input.leftHanded; k: 0.95 }
                }
                Row2 {
                    title: qsTr("Pointer speed")
                    ValueSlider { width: 150; name: qsTr("Pointer speed"); from: -1; to: 1; step: 0.1; value: Input.mouseSpeed; onMoved: (v) => Input.set("mouseSpeed", v) }
                }
                Row2 {
                    title: qsTr("Natural scrolling"); sub: qsTr("Content moves the way the wheel turns")
                    Toggle { name: qsTr("Natural scrolling"); checked: Input.mouseNatural; onToggled: (on) => Input.set("mouseNatural", on) }
                }
                Row2 {
                    title: qsTr("Primary button"); sub: qsTr("Right, for the left hand")
                    Row {
                        spacing: 8
                        Accessible.role: Accessible.Grouping
                        Accessible.name: qsTr("Primary button")
                        Repeater {
                            model: [{ label: qsTr("Left"), value: false }, { label: qsTr("Right"), value: true }]
                            delegate: Choice {
                                required property var modelData
                                width: 62; height: 64
                                on: Input.leftHanded === modelData.value
                                name: modelData.label
                                onPicked: Input.set("leftHanded", modelData.value)
                                MouseShape { anchors.horizontalCenter: parent.horizontalCenter; y: 7; k: 0.5; rightPrimary: parent.modelData.value }
                                Text { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 5; text: parent.modelData.label
                                       color: parent.on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: parent.on ? Font.DemiBold : Font.Normal }
                            }
                        }
                    }
                }
                Row2 {
                    title: qsTr("Pointer size")
                    Row {
                        spacing: 6
                        Accessible.role: Accessible.Grouping
                        Accessible.name: qsTr("Pointer size")
                        Repeater {
                            model: [{ label: qsTr("Normal"), value: 24, px: 14 }, { label: qsTr("Large"), value: 32, px: 19 }, { label: qsTr("Larger"), value: 48, px: 25 }]
                            delegate: Choice {
                                required property var modelData
                                width: 46; height: 46
                                on: Input.cursorSize === modelData.value
                                name: modelData.label
                                tip: qsTr("%1 pointer").arg(modelData.label)
                                onPicked: Input.set("cursorSize", modelData.value)
                                Shape {
                                    id: arrow
                                    anchors.centerIn: parent
                                    width: parent.modelData.px * 13 / 17; height: parent.modelData.px
                                    preferredRendererType: Shape.CurveRenderer
                                    ShapePath {
                                        scale: Qt.size(arrow.height / 17, arrow.height / 17)
                                        fillColor: page.c.mono ? page.c.text : "#0F172A"
                                        strokeColor: page.c.mono ? page.c.bg : "#FFFFFF"
                                        strokeWidth: 1.1
                                        joinStyle: ShapePath.RoundJoin
                                        PathSvg { path: "M1 1v13l3.4-3.1 2.4 5.3 2.3-1-2.4-5.2h4.6z" }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            Card {
                visible: Input.touchpad
                width: (parent.width - 14) / 2
                padding: 16
                Item {
                    width: parent.width; height: 74
                    CardTitle { anchors.verticalCenter: parent.verticalCenter; text: Input.magicTrackpad ? qsTr("Magic Trackpad") : qsTr("Touchpad") }
                    // The pad, with what a tap or a right-click is
                    Rectangle {
                        id: pad
                        anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                        width: 104; height: 66
                        radius: page.c.square ? 0 : 8
                        color: page.c.mono ? page.c.bg : page.t.dark ? "#3F3F46" : "#F1F5F9"
                        border.width: 1.5; border.color: page.c.mono ? page.c.text : page.t.dark ? "#18181B" : "#94A3B8"
                        Rectangle { visible: !Input.twoFingerRightClick; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 3
                                    width: parent.width * 0.4; height: parent.height * 0.32; radius: page.c.square ? 0 : 5
                                    color: page.c.mono ? page.c.text : Paint.alpha(page.c.accent, 0.3) }
                        Repeater {
                            model: Input.twoFingerRightClick ? [[0.36, 0.42], [0.56, 0.42]] : [[0.4, 0.4]]
                            delegate: Rectangle {
                                required property var modelData
                                x: pad.width * modelData[0] - 7; y: pad.height * modelData[1] - 7
                                width: 14; height: 14; radius: 7
                                color: page.c.mono ? page.c.text : Paint.alpha(page.c.accent, Input.tapToClick ? 0.85 : 0.35)
                                border.width: 2; border.color: page.c.mono ? page.c.bg : Paint.alpha("#FFFFFF", 0.8)
                            }
                        }
                    }
                }
                Row2 {
                    title: qsTr("Tap to click"); sub: qsTr("A light tap counts as a click")
                    Toggle { name: qsTr("Tap to click"); checked: Input.tapToClick; onToggled: (on) => Input.set("tapToClick", on) }
                }
                Row2 {
                    title: qsTr("Natural scrolling"); sub: qsTr("Content moves with your fingers")
                    Toggle { name: qsTr("Natural scrolling on the touchpad"); checked: Input.touchNatural; onToggled: (on) => Input.set("touchNatural", on) }
                }
                Row2 {
                    title: qsTr("Off while typing"); sub: qsTr("So a palm doesn’t move the pointer")
                    Toggle { name: qsTr("Touchpad off while typing"); checked: Input.typingOff; onToggled: (on) => Input.set("typingOff", on) }
                }
                Row2 {
                    title: qsTr("Speed")
                    ValueSlider { width: 150; name: qsTr("Touchpad speed"); from: -1; to: 1; step: 0.1; value: Input.touchSpeed; onMoved: (v) => Input.set("touchSpeed", v) }
                }
                Row2 {
                    title: qsTr("Right-click")
                    Segmented { options: [{ label: qsTr("Two fingers"), value: true }, { label: qsTr("Corner"), value: false }]
                                current: Input.twoFingerRightClick; onPicked: (v) => Input.set("twoFingerRightClick", v) }
                }
            }
        }

        // ---- Trackpad gestures, on any touchpad ----
        GesturesCard {
            id: gesturesCard
            visible: Input.touchpad
            width: parent.width
            host: page.host
        }
    }

    // ================= Shortcuts =================
    Column {
        visible: page.showShortcuts
        width: parent.width
        spacing: 14

        LinkText { text: qsTr("‹ Keyboard & Mouse"); onClicked: { page.stopWaiting(); page.showShortcuts = false } }
        PageHero {
            width: parent.width
            hue: page.hueColor
            padding: 16
            Item {
                width: parent.width; height: Math.max(keysArt.height, shortCol.implicitHeight)
                Row {
                    id: keysArt
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Cap { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Super"); height: 30 }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: "+"; color: page.c.muted; font.pixelSize: Theme.fs(14) }
                    Cap { anchors.verticalCenter: parent.verticalCenter; text: "T"; height: 30; width: 30 }
                }
                Column {
                    id: shortCol
                    x: keysArt.width + 20
                    width: parent.width - x - resetLink.width - 20
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    Text { text: qsTr("The desktop’s shortcuts"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                    Text { id: shortHint; width: parent.width; wrapMode: Text.Wrap
                           text: page.waiting !== "" ? qsTr("Press the new keys, with Super, Ctrl or Alt. Esc cancels.")
                                                     : qsTr("Click a shortcut and press the keys you want instead.")
                           color: page.waiting !== "" ? page.c.accent : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                           font.weight: page.waiting !== "" ? Font.DemiBold : Font.Normal }
                }
                LinkText { id: resetLink; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; visible: Input.anyShortcutChanged; text: qsTr("Reset all")
                           onClicked: { page.stopWaiting(); Input.resetShortcuts() } }
            }
        }
        Text {
            visible: page.keyError !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: page.keyError
            color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        }
        // The shortcut sheet (the shell's keysheet.h): hold Super and it shows
        Card {
            id: sheetCard
            width: parent.width
            padding: 16
            // (the shell's choices; an older 0.6, 1 or 1.5 is five seconds again: shell.cpp)
            readonly property string hold: ["off", "2", "3", "5"].indexOf(String(Appearance.prefs["sheet.hold"] ?? "")) >= 0 ? String(Appearance.prefs["sheet.hold"]) : "5"
            readonly property string view: String(Appearance.prefs["sheet.view"] ?? "keys")
            readonly property string superKey: Input.macKeys && Input.macKeyboards.length > 0 ? "⌘" : qsTr("Super")
            function set(key, value) { const why = ControlPanel.setPref(key, value); if (why && page.host) page.host.toast(why) }
            Item {
                width: parent.width; height: Math.max(52, sheetWords.implicitHeight) + 12
                // What comes up: a few keys, some lit, or lines
                Rectangle {
                    id: sheetPic
                    width: 96; height: 52
                    radius: page.c.square ? 0 : 6
                    opacity: sheetCard.hold === "off" ? 0.45 : 1
                    color: page.c.bg
                    border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                    Repeater {
                        model: sheetCard.view === "list" ? 0 : 21
                        Rectangle {
                            required property int index
                            readonly property bool lit: [1, 4, 5, 9, 12, 19].indexOf(index) >= 0
                            readonly property bool held: index === 15
                            x: 7 + (index % 7) * 12; y: 8 + Math.floor(index / 7) * 13
                            width: 10; height: 10; radius: page.c.square ? 0 : 2
                            color: held ? (page.c.mono ? page.c.text : page.c.accent) : lit ? (page.c.mono ? page.c.text : Paint.alpha(page.c.accent, 0.35)) : "transparent"
                            border.width: 1; border.color: held || lit ? (page.c.mono ? page.c.text : page.c.accent) : page.c.divider
                        }
                    }
                    Repeater {
                        model: sheetCard.view === "list" ? 8 : 0
                        Row {
                            required property int index
                            x: 9 + (index % 2) * 41; y: 9 + Math.floor(index / 2) * 10
                            spacing: 4
                            Rectangle { width: 7; height: 5; color: page.c.mono ? page.c.text : page.c.accent }
                            Rectangle { width: [22, 18, 24, 16][parent.index % 4]; height: 5; color: page.c.mono ? page.c.text : page.c.divider }
                        }
                    }
                }
                Column {
                    id: sheetWords
                    x: sheetPic.width + 16
                    width: parent.width - x - showSheet.width - 16
                    spacing: 2
                    CardTitle { text: qsTr("The shortcut sheet") }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: sheetCard.hold === "off" ? qsTr("Holding %1 does nothing. %1 and / still opens the sheet.").arg(sheetCard.superKey)
                                                          : qsTr("Hold %1 and the sheet shows what each key does. / keeps it open.").arg(sheetCard.superKey)
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                }
                PushButton { id: showSheet; anchors.right: parent.right; y: 10; text: qsTr("Show it"); onClicked: Input.showSheet() }
            }
            Row2 {
                title: qsTr("Comes after holding"); sub: qsTr("A quick tap still opens Apps")
                Segmented { options: [{ label: qsTr("Never"), value: "off" }, { label: qsTr("2 s"), value: "2" }, { label: qsTr("3 s"), value: "3" }, { label: qsTr("5 seconds"), value: "5" }]
                            current: sheetCard.hold; onPicked: (v) => sheetCard.set("sheet.hold", v) }
            }
            Row2 {
                title: qsTr("Looks like"); sub: Theme.textScale >= 1.25 ? qsTr("With text this large it’s always the list") : ""
                Segmented { options: [{ label: qsTr("A keyboard"), value: "keys" }, { label: qsTr("A list"), value: "list" }]
                            current: sheetCard.view; onPicked: (v) => sheetCard.set("sheet.view", v) }
            }
        }
        // Catches the keys while one waits (the desktop's own shortcuts are
        // off meanwhile, so they arrive here)
        Item {
            id: catcher
            width: 1; height: 1
            focus: page.waiting !== ""
            Keys.onPressed: (e) => {
                e.accepted = true
                if (e.key === Qt.Key_Escape && e.modifiers === Qt.NoModifier) { page.stopWaiting(); return }
                const b = Input.bindingFor(e.nativeScanCode, e.modifiers)
                if (b === "") return            // a modifier on its own: wait for the key
                const id = page.waiting
                page.stopWaiting()
                page.keyError = Input.setShortcut(id, b)
            }
        }
        Row {
            width: parent.width
            spacing: 14
            Repeater {
                model: [Input.shortcutGroups.slice(0, 2), Input.shortcutGroups.slice(2)]
                delegate: Column {
                    id: col
                    required property var modelData
                    width: (parent.width - 14) / 2
                    spacing: 14
                    Repeater {
                        model: col.modelData
                        delegate: Card {
                            id: group
                            required property var modelData
                            width: col.width
                            padding: 12
                            Text { text: group.modelData.title; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                   font.letterSpacing: 0.5; bottomPadding: 4 }
                            Repeater {
                                model: group.modelData.items
                                delegate: Rectangle {
                                    id: sc
                                    required property var modelData
                                    readonly property bool isWaiting: page.waiting === modelData.id
                                    width: parent.width
                                    height: Math.max(32, whatCol.implicitHeight + 10)
                                    radius: page.c.square ? 0 : 6
                                    color: isWaiting ? Qt.alpha(page.c.accent, page.c.mono ? 0.15 : 0.12) : scMouse.containsMouse && modelData.editable ? page.c.hover : "transparent"
                                    Accessible.role: Accessible.Button
                                    Accessible.name: modelData.what + ": " + modelData.keys.join(" ")
                                    Column {
                                        id: whatCol
                                        x: 8; anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - keysRow.width - 28
                                        Text { width: parent.width; wrapMode: Text.Wrap; text: sc.modelData.what; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                                               font.weight: sc.modelData.changed ? Font.DemiBold : Font.Normal }
                                        Text { visible: sc.modelData.also !== ""; text: sc.modelData.also; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                                    }
                                    Row {
                                        id: keysRow
                                        anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                                        spacing: 4
                                        Text { visible: sc.isWaiting; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Press the new keys…")
                                               color: page.c.accent; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                        Text { visible: !sc.isWaiting && sc.modelData.keys.length === 0; anchors.verticalCenter: parent.verticalCenter; text: qsTr("None")
                                               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                                        Repeater {
                                            model: sc.isWaiting ? [] : sc.modelData.keys
                                            delegate: Cap { required property var modelData; text: modelData }
                                        }
                                    }
                                    MouseArea {
                                        id: scMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        enabled: sc.modelData.editable
                                        cursorShape: sc.modelData.editable ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: {
                                            page.keyError = ""
                                            if (page.waiting === sc.modelData.id) { page.stopWaiting(); return }
                                            page.waiting = sc.modelData.id
                                            Input.waitForKeys(true)
                                            catcher.forceActiveFocus()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Apps keep their own shortcuts (Ctrl+C and so on); these are the desktop’s. Quarters of the screen are Super+Shift and an arrow.")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
