import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Accessibility › Typing help (canvas board AccessibilityMore,
// step "Sticky & slow keys"): sticky keys with what they do drawn as keys
// (Shift, let go, then a → A), slow and bounce keys each with a chart of
// key presses that follows its slider (which presses count, which don't),
// and the keyboard's own way to turn them on (Shift five times, or held
// eight seconds: the shell asks first). The keys themselves are Zirah's
// compositor plugin (src/a11y-plugin); the shell keeps the settings
// (shell.json prefs a11y.sticky, a11y.slow, a11y.slowDelay in tenths of a
// second, a11y.bounce, a11y.bounceDelay in twentieths, a11y.keysShortcut)
// and passes them on at once. Loaded by AccessibilityPage.qml for the
// sub-page "typing" (`page.go("")` goes back).
Column {
    id: tp
    property var host
    property var page
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#D97706"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var prefs: Appearance.prefs
    function pref(key, fallback) { const v = prefs[key]; return v === undefined ? fallback : v }
    function set(key, value) { const why = ControlPanel.setPref(key, value); if (why && host) host.toast(why) }
    readonly property bool sticky: pref("a11y.sticky", false) === true
    readonly property bool slow: pref("a11y.slow", false) === true
    readonly property bool bounce: pref("a11y.bounce", false) === true
    // Seconds, from the settings' tenths and twentieths
    readonly property real slowSecs: Math.max(1, Number(pref("a11y.slowDelay", 30))) / 10
    readonly property real bounceSecs: Number(pref("a11y.bounceDelay", 25)) / 20
    function secs(s) { return Number(s).toLocaleString(Qt.locale(), "f", Math.abs(s * 10 - Math.round(s * 10)) < 0.001 ? 1 : 2) + " s" }
    readonly property color ink: c.mono ? c.text : hue.ink
    readonly property color amber: c.mono ? c.text : hueColor

    // ---- pieces --------------------------------------------------------------------
    // A key on a keyboard; lit: the one sticky keys holds (amber)
    component Key: Rectangle {
        id: key
        property string label
        property bool lit: false
        property real h: 34
        width: Math.max(h, keyText.implicitWidth + 20); height: h
        radius: tp.c.square ? 0 : 7
        color: lit ? tp.amber : (tp.c.mono ? tp.c.bg : tp.c.card)
        border.width: 1
        border.color: lit ? (tp.c.mono ? tp.c.text : Qt.darker(tp.hueColor, 1.25)) : (tp.c.mono ? tp.c.text : tp.c.cardBorder)
        // The key's edge, as a key is drawn
        Rectangle {
            visible: !tp.c.mono
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 1 }
            height: 3
            radius: parent.radius
            color: Qt.rgba(0, 0, 0, key.lit ? 0.18 : 0.07)
        }
        Text { id: keyText; anchors.centerIn: parent; anchors.verticalCenterOffset: -1; text: key.label
               color: key.lit ? (tp.c.mono ? tp.c.bg : "#FFFFFF") : tp.c.text
               font.family: tp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
    }
    component Muted: Text {
        color: tp.c.muted; font.family: tp.t.font; font.pixelSize: Theme.fs(11.5)
    }
    // A press on a chart: solid when it counts, hatched when it's ignored
    component Press: Item {
        id: press
        property bool typed: true
        property string label
        height: 16
        Rectangle {
            id: barBox
            width: press.width; height: parent.height
            radius: tp.c.square ? 0 : 4
            color: press.typed ? tp.amber : "transparent"
            border.width: press.typed ? 0 : 1
            border.color: tp.c.muted
            clip: true
            // Hatching for an ignored press
            Repeater {
                model: press.typed ? 0 : Math.ceil((barBox.width + barBox.height) / 5) + 1
                delegate: Rectangle {
                    required property int index
                    x: index * 5 - barBox.height; y: -4
                    width: 1.2; height: barBox.height * 2
                    rotation: 45
                    transformOrigin: Item.Top
                    color: tp.c.mono ? tp.c.text : Paint.alpha(tp.c.muted, 0.55)
                }
            }
        }
        Text {
            x: press.width + 5; anchors.verticalCenter: parent.verticalCenter
            text: press.label + (press.typed ? qsTr(" · typed") : qsTr(" · ignored"))
            color: press.typed ? tp.c.text : tp.c.muted
            font.family: tp.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold
        }
    }
    // A chart's dashed limit, with its label
    component Limit: Item {
        property string label
        width: 1
        Column {
            spacing: 3
            Repeater { model: Math.floor(parent.parent.height / 6); delegate: Rectangle { width: 1.5; height: 3; color: tp.amber } }
        }
        Text { x: 5; y: -2; text: parent.label; color: tp.ink; font.family: tp.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold }
    }

    // ---- the way back -------------------------------------------------------------------
    Row {
        spacing: 4
        visible: tp.page !== undefined && tp.page !== null
        Text {
            text: qsTr("Accessibility")
            color: backMouse.containsMouse ? tp.c.accent : tp.c.muted
            font.family: tp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
            font.underline: tp.c.mono && backMouse.containsMouse
            Accessible.role: Accessible.Link
            Accessible.name: qsTr("Back to Accessibility")
            MouseArea { id: backMouse; anchors.fill: parent; anchors.margins: -3; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: if (tp.page && tp.page.go) tp.page.go("") }
        }
        Text { text: "›  " + qsTr("Typing help"); color: tp.c.muted; font.family: tp.t.font; font.pixelSize: Theme.fs(12.5) }
    }

    // ---- sticky keys ---------------------------------------------------------------------
    PageHero {
        width: parent.width
        hue: tp.hueColor
        padding: 16
        Item {
            width: parent.width
            height: Math.max(stickyLeft.implicitHeight, seqs.implicitHeight)
            Column {
                id: stickyLeft
                width: 260
                spacing: 8
                Item {
                    width: parent.width; height: 30
                    Rectangle {
                        id: stickyIcon
                        width: 30; height: 30
                        radius: tp.c.square ? 0 : 8
                        color: tp.c.mono ? tp.c.bg : tp.hue.soft
                        border.width: tp.c.mono ? 1 : 0; border.color: tp.c.text
                        PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2; path: "M12 4l8 8h-4.5v7h-7v-7H4z"; color: tp.ink }
                    }
                    Text { x: 40; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Sticky keys"); color: tp.c.text
                           font.family: tp.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                    Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Sticky keys")
                             checked: tp.sticky; onToggled: (on) => tp.set("a11y.sticky", on) }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Press Shift, Ctrl, Alt or Super, let go, then the next key: no need to hold two at once. Press one twice to lock it.")
                    color: tp.c.muted; font.family: tp.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                }
                // What the top bar shows: held for the next key, and locked
                Flow {
                    width: parent.width
                    spacing: 6
                    Muted { height: 22; verticalAlignment: Text.AlignVCenter; text: qsTr("Top bar shows") }
                    Rectangle {
                        width: shiftChip.implicitWidth + 16; height: 22
                        radius: tp.c.square ? 0 : 11
                        color: tp.amber
                        Row { id: shiftChip; anchors.centerIn: parent; spacing: 4
                              PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.4; path: "M12 4l8 8h-4.5v7h-7v-7H4z"; color: tp.c.mono ? tp.c.bg : "#FFFFFF" }
                              Text { text: qsTr("Shift"); color: tp.c.mono ? tp.c.bg : "#FFFFFF"; font.family: tp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold } }
                        Accessible.role: Accessible.StaticText
                        Accessible.name: qsTr("Shift held for the next key")
                    }
                    Rectangle {
                        width: ctrlChip.implicitWidth + 16; height: 22
                        radius: tp.c.square ? 0 : 11
                        color: "transparent"
                        border.width: 1.5; border.color: tp.amber
                        Row { id: ctrlChip; anchors.centerIn: parent; spacing: 4
                              PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.4; path: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"; color: tp.ink }
                              Text { text: qsTr("Ctrl"); color: tp.ink; font.family: tp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold } }
                        Accessible.role: Accessible.StaticText
                        Accessible.name: qsTr("Ctrl locked on")
                    }
                }
            }
            // Three examples, drawn as keys
            Column {
                id: seqs
                x: stickyLeft.width + 24
                width: parent.width - x
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Repeater {
                    model: [{ a: qsTr("⇧ Shift"), then: qsTr("let go, then"), b: "a", bLit: false, out: "A", big: true },
                            { a: qsTr("Ctrl"), then: qsTr("let go, then"), b: "c", bLit: false, out: qsTr("Copy"), big: false },
                            { a: qsTr("Ctrl"), then: qsTr("twice"), b: qsTr("Ctrl"), bLit: true, out: qsTr("Ctrl stays down until pressed again"), big: false }]
                    delegate: Row {
                        required property var modelData
                        spacing: 8
                        Accessible.role: Accessible.StaticText
                        Accessible.name: modelData.a + " " + modelData.then + " " + modelData.b + ": " + modelData.out
                        Key { label: modelData.a; lit: true }
                        Muted { anchors.verticalCenter: parent.verticalCenter; text: modelData.then }
                        Key { label: modelData.b; lit: modelData.bLit }
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2; path: "M5 12h14 M13 6l6 6-6 6"; color: tp.c.muted }
                        Rectangle {
                            width: outText.implicitWidth + 24; height: 34
                            radius: tp.c.square ? 0 : 7
                            color: tp.c.mono ? tp.c.bg : tp.c.card
                            border.width: 1; border.color: tp.c.mono ? tp.c.text : tp.c.cardBorder
                            Text { id: outText; anchors.centerIn: parent; text: modelData.out; color: tp.c.text
                                   font.family: tp.t.font; font.pixelSize: Theme.fs(modelData.big ? 18 : 12.5); font.weight: Font.DemiBold }
                        }
                    }
                }
            }
        }
    }

    // ---- slow and bounce keys, each with its chart --------------------------------------------
    Row {
        width: parent.width
        spacing: 12
        Repeater {
            model: ["slow", "bounce"]
            delegate: Card {
                id: chartCard
                required property string modelData
                readonly property bool isSlow: modelData === "slow"
                readonly property bool on: isSlow ? tp.slow : tp.bounce
                readonly property real limit: isSlow ? tp.slowSecs : tp.bounceSecs
                // The chart's span: enough for its presses and the limit
                readonly property real span: isSlow ? Math.max(0.7, limit + 0.15) : Math.max(1.4, limit + 0.3)
                // Slow keys: four presses, by how long each was held
                readonly property var slowPresses: [{ k: "d", held: 0.06 }, { k: "o", held: 0.45 }, { k: "g", held: 0.1 }, { k: "g", held: 0.38 }]
                // Bounce keys: five presses of e over time; a press too soon
                // after the last let-go is ignored (every let-go counts)
                readonly property var bouncePresses: {
                    const at = [0, 0.16, 0.33, 0.9, 1.04]
                    const out = []
                    let lastUp = -100
                    for (const t of at) {
                        out.push({ k: "e", at: t, typed: t - lastUp >= limit })
                        lastUp = t + 0.04
                    }
                    return out
                }
                width: (parent.width - 12) / 2
                padding: 14
                spacing: 8
                Item {
                    width: parent.width; height: 24
                    Text { anchors.verticalCenter: parent.verticalCenter; text: chartCard.isSlow ? qsTr("Slow keys") : qsTr("Bounce keys")
                           color: tp.c.text; font.family: tp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                    Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                             name: chartCard.isSlow ? qsTr("Slow keys") : qsTr("Bounce keys")
                             checked: chartCard.on; onToggled: (on) => tp.set(chartCard.isSlow ? "a11y.slow" : "a11y.bounce", on) }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: chartCard.isSlow ? qsTr("A key counts only once it has been held a moment, so brushing a key types nothing.")
                                           : qsTr("A key pressed again right away is ignored, so a shaky press types one letter, not three.")
                    color: tp.c.muted; font.family: tp.t.font; font.pixelSize: Theme.fs(11.5)
                }
                // The chart
                Rectangle {
                    id: chart
                    width: parent.width; height: 118
                    radius: tp.c.square ? 0 : 6
                    color: tp.c.mono ? tp.c.bg : Paint.alpha(tp.c.text, 0.035)
                    border.width: tp.c.mono ? 1 : 0; border.color: tp.c.text
                    Accessible.role: Accessible.Graphic
                    Accessible.name: chartCard.isSlow ? qsTr("Four key presses by how long each was held; those shorter than %1 are ignored").arg(tp.secs(chartCard.limit))
                                                      : qsTr("Five presses of e over time; repeats within %1 are ignored").arg(tp.secs(chartCard.limit))
                    readonly property real plotX: 8
                    readonly property real plotW: width - 16 - 70
                    function xAt(s) { return plotX + Math.min(1, s / chartCard.span) * plotW }
                    Limit {
                        x: chart.xAt(chartCard.limit); y: 6
                        height: chart.height - 26
                        label: chartCard.isSlow ? qsTr("held %1").arg(tp.secs(chartCard.limit)) : qsTr("within %1").arg(tp.secs(chartCard.limit))
                    }
                    Repeater {
                        model: chartCard.isSlow ? chartCard.slowPresses : chartCard.bouncePresses
                        delegate: Press {
                            required property var modelData
                            required property int index
                            x: chartCard.isSlow ? chart.plotX : chart.xAt(modelData.at)
                            y: 18 + index * (chartCard.isSlow ? 20 : 16)
                            height: chartCard.isSlow ? 16 : 13
                            width: chartCard.isSlow ? Math.max(3, chart.xAt(modelData.held) - chart.plotX) : 7
                            typed: chartCard.isSlow ? modelData.held >= chartCard.limit : modelData.typed
                            label: modelData.k
                        }
                    }
                    // The time axis
                    Row {
                        x: chart.plotX; y: chart.height - 15
                        width: chart.plotW
                        Repeater {
                            model: 4
                            delegate: Muted {
                                required property int index
                                width: index < 3 ? chart.plotW / 3 : implicitWidth
                                text: index === 0 ? "0" : tp.secs(Math.round(chartCard.span * index / 3 * 10) / 10)
                                font.pixelSize: Theme.fs(9.5)
                            }
                        }
                    }
                }
                Item {
                    width: parent.width; height: 24
                    ValueSlider {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 70
                        name: chartCard.isSlow ? qsTr("How long a key is held first") : qsTr("How soon a repeat is ignored")
                        from: chartCard.isSlow ? 1 : 0.1; to: chartCard.isSlow ? 10 : 2; step: chartCard.isSlow ? 1 : 0.1
                        value: chartCard.isSlow ? chartCard.limit * 10 : chartCard.limit
                        onMoved: (v) => chartCard.isSlow ? tp.set("a11y.slowDelay", Math.round(v))
                                                         : tp.set("a11y.bounceDelay", Math.round(v * 20))
                    }
                    Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: tp.secs(chartCard.limit)
                           color: tp.c.text; font.family: tp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                }
            }
        }
    }

    // ---- from the keyboard ---------------------------------------------------------------
    Card {
        width: parent.width
        padding: 12
        Item {
            width: parent.width
            height: Math.max(28, fromRow.implicitHeight)
            Flow {
                id: fromRow
                width: parent.width - 60
                anchors.verticalCenter: parent.verticalCenter
                spacing: 14
                Text { height: 24; verticalAlignment: Text.AlignVCenter; text: qsTr("From the keyboard"); color: tp.c.text
                       font.family: tp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Row {
                    spacing: 5
                    Key { label: qsTr("Shift"); h: 22 }
                    Muted { height: 22; verticalAlignment: Text.AlignVCenter; text: qsTr("five times: sticky keys") }
                }
                Row {
                    spacing: 5
                    Key { label: qsTr("Shift"); h: 22 }
                    Muted { height: 22; verticalAlignment: Text.AlignVCenter; text: qsTr("held 8 s: slow keys") }
                }
                Muted { height: 22; verticalAlignment: Text.AlignVCenter; text: qsTr("Asks before turning on or off") }
            }
            Toggle {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Shift five times or held eight seconds asks")
                checked: tp.pref("a11y.keysShortcut", true) === true
                onToggled: (on) => tp.set("a11y.keysShortcut", on)
            }
        }
    }
}
