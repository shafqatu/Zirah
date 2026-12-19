import QtQuick
import Ferrix.Ui
import Ferrix.App
import Ferrix.ControlPanel
import "Paint.js" as Paint

// Control Panel › Accessibility › On-screen keyboard (canvas board
// AccessibilityMore, card "On-screen keyboard" and step "On-screen
// keyboard"): the switch with a live picture of the keyboard at the size
// picked, when it comes up (a tap in a text box, or whenever a text box has
// the focus), and its size. The keyboard is the shell's own
// (src/shell/OnScreenKeyboard.qml, typing.cpp): in text boxes it types
// through Fcitx 5's Ferrix add-on, so every way of typing in Language &
// Region › Typing works from it, with the candidates on its strip; elsewhere
// it presses keys through the shell's virtual keyboard. Prefs a11y.osk,
// a11y.oskWhen ("touch" | "always"), a11y.oskSize ("S" | "M" | "L").
// Loaded by AccessibilityPage.qml for the sub-page "keyboard".
Column {
    id: op
    property var host
    property var page
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#2563EB"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var prefs: Appearance.prefs
    function pref(key, fallback) { const v = prefs[key]; return v === undefined ? fallback : v }
    function set(key, value) { const why = ControlPanel.setPref(key, value); if (why && host) host.toast(why) }
    readonly property bool on: pref("a11y.osk", false) === true
    readonly property string when: pref("a11y.oskWhen", "touch")
    readonly property string size: pref("a11y.oskSize", "M")
    readonly property real keyScale: size === "S" ? 0.82 : size === "L" ? 1.2 : 1
    readonly property string st: t.style || ""

    // A key as the keyboard draws it in this look
    component Key: Rectangle {
        id: key
        property string label
        property real w: 1
        property bool hot: false
        property bool dim: false
        width: Math.round((w * 30 + (w - 1) * 4) * op.keyScale); height: Math.round(30 * op.keyScale)
        radius: op.c.square ? 0 : (op.st === "gray" ? 3 : 5)
        color: hot ? (op.c.mono ? op.c.text : op.st === "unix" ? "#5D6F99" : op.st === "gray" ? "#3F3FA0" : op.c.accent)
                   : dim ? (op.c.mono ? op.c.bg : op.st === "unix" ? "#AEB3C1" : op.st === "gray" ? "#DADADA" : Paint.isDark(op.c) ? Qt.rgba(1, 1, 1, 0.06) : "#E8EDF4")
                   : (op.c.mono ? op.c.bg : op.st === "unix" ? "#C3C7D2" : op.st === "gray" ? "#EEEEEE" : Paint.isDark(op.c) ? Qt.rgba(1, 1, 1, 0.12) : "#FFFFFF")
        border.width: 1
        border.color: op.c.mono || op.st === "gray" ? "#000000" : op.st === "unix" ? "#2A2D38" : Paint.isDark(op.c) ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0.06, 0.09, 0.16, 0.13)
        Text {
            anchors.centerIn: parent
            text: key.label
            color: key.hot ? (op.c.mono ? op.c.bg : "#FFFFFF") : (op.c.mono || op.st === "gray" || op.st === "unix" ? "#000000" : op.c.text)
            font.family: op.t.font; font.pixelSize: Math.round(Theme.fs(11) * op.keyScale)
        }
    }
    component Choice: Rectangle {
        id: choice
        property bool on
        property string name
        property string sub
        signal picked()
        height: Math.max(58, choiceText.implicitHeight + 20)
        radius: op.c.itemRadius
        color: on ? (op.c.mono ? op.c.bg : Paint.alpha(op.c.accent, 0.08)) : (op.c.mono ? op.c.bg : op.c.card)
        border.width: on ? 2 : 1
        border.color: on ? (op.c.mono ? op.c.text : op.c.accent) : op.c.cardBorder
        Column {
            id: choiceText
            x: 12; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 24
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: choice.name; color: op.c.text; font.family: op.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: choice.sub; color: op.c.muted; font.family: op.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: choice.picked() }
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.description: sub
        Accessible.checked: on
        Accessible.onPressAction: choice.picked()
    }

    // ---- the way back -------------------------------------------------------------------
    Row {
        spacing: 4
        Text {
            text: qsTr("Accessibility")
            color: backMouse.containsMouse ? op.c.accent : op.c.muted
            font.family: op.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
            font.underline: op.c.mono && backMouse.containsMouse
            Accessible.role: Accessible.Link
            Accessible.name: qsTr("Back to Accessibility")
            MouseArea { id: backMouse; anchors.fill: parent; anchors.margins: -3; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: if (op.page && op.page.go) op.page.go(""); else if (op.host) op.host.open("accessibility") }
        }
        Text { text: "›  " + qsTr("On-screen keyboard"); color: op.c.muted; font.family: op.t.font; font.pixelSize: Theme.fs(12.5) }
    }

    // ---- the switch and the keyboard, as it will look -------------------------------------
    PageHero {
        width: parent.width
        hue: op.hueColor
        padding: 16
        Column {
            width: parent.width
            spacing: 12
            Item {
                width: parent.width; height: 30
                Rectangle {
                    id: kbBox
                    width: 30; height: 30
                    radius: op.c.square ? 0 : 8
                    color: op.c.mono ? op.c.bg : op.hue.soft
                    border.width: op.c.mono ? 1 : 0; border.color: op.c.text
                    PathIcon { anchors.centerIn: parent; size: 17; path: "M3 6h18v12H3z M7 10h.01 M11 10h.01 M15 10h.01 M7 14h10"; color: op.c.mono ? op.c.text : op.hue.ink }
                }
                Column {
                    anchors { left: kbBox.right; leftMargin: 10; right: kbSwitch.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    Text { text: qsTr("On-screen keyboard"); color: op.c.text; font.family: op.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                           Accessible.role: Accessible.Heading }
                    Text { width: parent.width; elide: Text.ElideRight; color: op.c.muted; font.family: op.t.font; font.pixelSize: Theme.fs(12)
                           text: !op.on ? qsTr("Off. Turn it on to type with the pointer or a touch screen.")
                                 : op.when === "always" ? qsTr("Comes up whenever a text box has the focus.")
                                 : qsTr("Comes up when you tap a text box on a touch screen.") }
                }
                Toggle {
                    id: kbSwitch
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    name: qsTr("On-screen keyboard")
                    checked: op.on
                    onToggled: (want) => op.set("a11y.osk", want)
                }
            }
            // The keyboard as it will show, at the size picked
            Rectangle {
                width: parent.width
                height: kbPicture.height + 24
                radius: op.c.square ? 0 : 10
                color: op.c.mono ? op.c.bg : op.st === "unix" ? "#9EA3B2" : op.st === "gray" ? "#C0C0C0"
                       : Paint.isDark(op.c) ? Qt.rgba(0, 0, 0, 0.3) : Qt.rgba(1, 1, 1, 0.72)
                border.width: 1; border.color: op.c.mono ? op.c.text : op.hue.border
                opacity: op.on ? 1 : 0.72
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("The on-screen keyboard at the size picked")
                Column {
                    id: kbPicture
                    property bool upright: true      // (Q on the left, in every language)
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 12
                    spacing: Math.round(4 * op.keyScale)
                    // The candidate strip (Pinyin typing "nihao")
                    Row {
                        spacing: 10
                        height: Math.round(22 * op.keyScale)
                        Text { anchors.verticalCenter: parent.verticalCenter; text: "ni'hao"; color: op.c.muted; font.family: op.t.monoFont || "monospace"; font.pixelSize: Math.round(Theme.fs(11) * op.keyScale) }
                        Repeater {
                            model: ["你好", "拟好", "你", "尼"]
                            delegate: Text {
                                required property string modelData
                                required property int index
                                anchors.verticalCenter: parent.verticalCenter
                                text: (index + 1) + " " + modelData
                                color: index === 0 ? (op.c.mono ? op.c.text : op.c.accent) : op.c.text
                                font.family: op.t.font; font.pixelSize: Math.round(Theme.fs(12) * op.keyScale); font.weight: index === 0 ? Font.DemiBold : Font.Normal
                            }
                        }
                    }
                    Repeater {
                        model: [
                            [["q"], ["w"], ["e"], ["r"], ["t"], ["y"], ["u"], ["i"], ["o"], ["p"], ["⌫", 1.5]],
                            [["a"], ["s"], ["d"], ["f"], ["g"], ["h", 1, true], ["j"], ["k"], ["l"], ["↵", 2]],
                            [["⇧", 1.5], ["z"], ["x"], ["c"], ["v"], ["b"], ["n"], ["m"], [","], ["."], ["⇧", 1]],
                            [["Ctrl", 1.5], ["☺", 1], ["", 6], ["拼", 1.5], ["←"], ["→"]]]
                        delegate: Row {
                            required property var modelData
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: Math.round(4 * op.keyScale)
                            Repeater {
                                model: parent.modelData
                                delegate: Key {
                                    required property var modelData
                                    label: modelData[0]
                                    w: modelData[1] || 1
                                    hot: modelData[2] === true && op.on
                                    dim: (modelData[1] || 1) > 1 && modelData[0] !== ""
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- when it comes up, and its size -----------------------------------------------------
    Card {
        width: parent.width
        padding: 16
        spacing: 12
        Text { text: qsTr("When it comes up"); color: op.c.text; font.family: op.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
        Row {
            width: parent.width
            spacing: 10
            Choice {
                width: (parent.width - 10) / 2
                on: op.when !== "always"
                name: qsTr("When I tap a text box")
                sub: qsTr("On a touch screen. With a mouse and keyboard it stays away until you open it from the top bar’s typing menu.")
                onPicked: op.set("a11y.oskWhen", "touch")
            }
            Choice {
                width: (parent.width - 10) / 2
                on: op.when === "always"
                name: qsTr("Whenever a text box has the focus")
                sub: qsTr("For typing with a pointer, a head mouse or switches.")
                onPicked: op.set("a11y.oskWhen", "always")
            }
        }
        Item {
            width: parent.width; height: 30
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Size"); color: op.c.text; font.family: op.t.font; font.pixelSize: Theme.fs(13) }
            Segmented {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                options: [{ label: qsTr("Small"), value: "S" }, { label: qsTr("Medium"), value: "M" }, { label: qsTr("Large"), value: "L" }]
                current: op.size
                fontSize: 12
                onPicked: (v) => op.set("a11y.oskSize", v)
            }
        }
    }

    // ---- how it types --------------------------------------------------------------------------
    Card {
        width: parent.width
        padding: 16
        spacing: 12
        Text { text: qsTr("How it types"); color: op.c.text; font.family: op.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
        Repeater {
            model: [
                { title: qsTr("Every way you type."), text: qsTr("Its keys go through Fcitx 5, Ferrix’s typing service, so Pinyin, Hangul or Japanese work from it as from a real keyboard; the candidates show on its strip. Ctrl+Space or its language key switches.") },
                { title: qsTr("Only the shell talks to it."), text: qsTr("It types through a small Ferrix add-on inside Fcitx that only the shell can reach; Fcitx’s own keyboard service, which any app could use, is left out.") },
                { title: qsTr("Emoji and symbols"), text: qsTr("Its ☺ key opens the same picker as Super+.") },
                { title: qsTr("At login"), text: qsTr("The login screen draws its own keyboard; your settings apply once you’re in.") }]
            delegate: Row {
                required property var modelData
                width: parent.width
                spacing: 8
                Rectangle { y: 6; width: 6; height: 6; radius: op.c.square ? 0 : 3; color: op.c.mono ? op.c.text : op.hueColor }
                Text {
                    width: parent.width - 14
                    wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    text: "<b>" + modelData.title + "</b> " + modelData.text
                    color: op.c.text; font.family: op.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }
}
