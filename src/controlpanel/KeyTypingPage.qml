import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Keyboard & Mouse › Typing (canvas board TypingClipboardEmoji,
// step "Settings"): clipboard history with today's copies on a timeline (when
// each came, and the moment they're all forgotten), how long copies stay,
// what's never kept, the emoji picker's skin tone and recent ones, and the
// pins. Control Panel sees counts and times only, never what was copied.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: Paint.hue("#0EA5E9", t, c)
    readonly property var prefs: Appearance.prefs
    function pref(key, fallback) { const v = prefs[key]; return v === undefined || v === "" ? fallback : v }
    function set(key, value) { const why = ControlPanel.setPref(key, value); if (why && host) host.toast(why) }
    readonly property bool on: pref("clip.history", "ask") === "on"
    readonly property string forget: pref("clip.forget", "logout")
    readonly property var excluded: String(pref("clip.exclude", "")).split(",").filter((x) => x !== "")
    Timer { interval: 20000; repeat: true; running: true; onTriggered: ClipSettings.refresh() }
    Component.onCompleted: ClipSettings.refresh()

    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Head: Text { color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
    component Chip: Rectangle {
        property alias label: chipText.text
        property bool strong: false
        width: chipText.implicitWidth + 16; height: 22; radius: page.c.square ? 0 : 11
        color: page.c.mono ? page.c.bg : strong ? Paint.alpha(page.hue.mid, 0.2) : Paint.alpha(page.hue.mid, 0.1)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Text { id: chipText; anchors.centerIn: parent; color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
    }

    KeyTabs { host: page.host; current: "typing" }

    // ---- Clipboard history, with today's timeline ----------------------------------
    PageHero {
        width: parent.width
        hue: "#0EA5E9"
        padding: 16
        Row {
            width: parent.width
            spacing: 18
            Column {
                width: 300
                spacing: 8
                Item {
                    width: parent.width; height: 26
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        Text { text: "📋"; font.pixelSize: Theme.fs(15) }
                        Head { text: qsTr("Clipboard history") }
                    }
                    Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Clipboard history")
                             checked: page.on; onToggled: (v) => page.set("clip.history", v ? "on" : "off") }
                }
                Small { width: parent.width; text: qsTr("Super+V shows your last copies by the text cursor. Kept on this computer only, in memory; nothing is synced.") }
                Flow {
                    width: parent.width; spacing: 6
                    Chip { label: qsTr("%1 copies now").arg(ClipSettings.count); strong: true }
                    Chip { label: qsTr("25 at most") }
                    Chip { label: qsTr("%1 pinned").arg(ClipSettings.pinned) }
                }
                Small { visible: pref("clip.history", "ask") === "ask"; width: parent.width
                        text: qsTr("Off until you press Super+V the first time; it asks then.") }
            }
            // Today: each copy on the line, then the moment they're all forgotten
            Rectangle {
                id: chart
                width: parent.width - 300 - 18; height: 128
                radius: page.c.itemRadius
                color: page.c.mono ? page.c.bg : page.c.card
                border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                readonly property int first: 9 * 60
                readonly property int last: Math.max(first + 300, new Date().getHours() * 60 + new Date().getMinutes() + 30)
                function xAt(minute) { return 14 + (width - 110) * (Math.max(first, Math.min(last, minute)) - first) / (last - first) }
                Text { x: 14; y: 10; text: qsTr("PINNED · STAY"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold }
                Row { x: 110; y: 8; spacing: 6
                      Repeater { model: Math.min(ClipSettings.pinned, 6)
                                 delegate: Rectangle { width: 14; height: 14; radius: 7; color: Paint.alpha("#A855F7", 0.25)
                                                       Text { anchors.centerIn: parent; text: "📌"; font.pixelSize: 8 } } } }
                Text { x: 14; y: 40; text: qsTr("TODAY"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold }
                Rectangle { x: 14; y: 74; width: parent.width - 110; height: 2; color: page.c.divider }
                Repeater {
                    model: ClipSettings.today
                    delegate: Rectangle {
                        required property var modelData
                        x: chart.xAt(modelData.minute) - 7; y: 60
                        width: 14; height: 14; radius: page.c.square ? 0 : 4
                        color: modelData.gone ? "transparent" : Paint.alpha(page.hue.mid, 0.3)
                        border.width: 1; border.color: modelData.gone ? page.c.divider : page.hue.mid
                    }
                }
                // Hours under the line
                // Every hour, or every few when the day is long (at most six labels)
                readonly property int step: Math.max(1, Math.ceil((last - first) / 60 / 6))
                Repeater {
                    model: Math.floor((chart.last - chart.first) / 60 / chart.step) + 1
                    delegate: Text {
                        required property int index
                        x: chart.xAt(chart.first + index * 60 * chart.step) - 12; y: 84
                        text: String(9 + index * chart.step).padStart(2, "0") + ":00"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(9)
                    }
                }
                // Now
                Rectangle { x: chart.xAt(new Date().getHours() * 60 + new Date().getMinutes()); y: 32; width: 2; height: 56; color: page.c.accent }
                // The end: log out (or an hour, or never)
                Rectangle {
                    anchors.right: parent.right; anchors.rightMargin: 10; y: 30
                    width: 86; height: 64; radius: page.c.itemRadius
                    color: "transparent"; border.width: 1; border.color: page.c.divider
                    Column { anchors.centerIn: parent; width: parent.width - 10; spacing: 2
                             Text { anchors.horizontalCenter: parent.horizontalCenter; text: page.forget === "never" ? "∞" : "⏏"; color: page.c.muted; font.pixelSize: Theme.fs(14) }
                             Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                                    text: page.forget === "hour" ? qsTr("each an hour later") : page.forget === "never" ? qsTr("kept until cleared") : qsTr("Log out: all gone but pins")
                                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(9) } }
                }
            }
        }
    }

    // ---- Forget, and never keep ------------------------------------------------------
    Row {
        width: parent.width
        spacing: 14
        Card {
            width: (parent.width - 14) * 0.48
            padding: 14
            spacing: 10
            Head { text: qsTr("Forget copies") }
            Row {
                width: parent.width
                spacing: 8
                Repeater {
                    model: [{ v: "hour", name: qsTr("After an hour"), sub: qsTr("Older copies go"), g: "◷" },
                            { v: "logout", name: qsTr("When you log out"), sub: qsTr("The default; pins stay"), g: "⏏" },
                            { v: "never", name: qsTr("Until I clear them"), sub: qsTr("Saved, locked with your login"), g: "🔒" }]
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool sel: page.forget === modelData.v
                        width: (parent.width - 16) / 3; height: 104
                        radius: page.c.itemRadius
                        color: sel ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, 0.08)) : (page.c.mono ? page.c.bg : page.c.card)
                        border.width: sel ? 2 : 1; border.color: sel ? (page.c.mono ? page.c.text : page.c.accent) : page.c.cardBorder
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.name
                        Accessible.checked: sel
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.set("clip.forget", parent.modelData.v) }
                        Column {
                            anchors.centerIn: parent; width: parent.width - 14; spacing: 4
                            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 28; height: 28; radius: 14
                                        color: parent.parent.sel ? (page.c.mono ? page.c.text : page.c.accent) : page.c.fieldBg
                                        Text { anchors.centerIn: parent; text: modelData.g; color: parent.parent.parent.sel ? "#FFFFFF" : page.c.muted; font.pixelSize: Theme.fs(12) } }
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: modelData.name; color: page.c.text
                                   font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: modelData.sub; color: page.c.muted
                                   font.family: page.t.font; font.pixelSize: Theme.fs(10) }
                        }
                    }
                }
            }
        }
        Card {
            width: (parent.width - 14) * 0.52
            padding: 14
            spacing: 8
            Head { text: qsTr("Never keep copies from") }
            // Always: Passwords and the keyring
            Item {
                width: parent.width; height: 34
                Text { anchors.verticalCenter: parent.verticalCenter; text: "🔑"; font.pixelSize: Theme.fs(14) }
                Column { x: 28; anchors.verticalCenter: parent.verticalCenter
                         Text { text: qsTr("Passwords and the keyring"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                         Small { text: qsTr("They mark copies secret") } }
                Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Always"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            }
            Repeater {
                model: page.excluded
                delegate: Item {
                    required property string modelData
                    width: parent.width; height: 32
                    Text { anchors.verticalCenter: parent.verticalCenter; text: "▣"; color: page.c.muted; font.pixelSize: Theme.fs(13) }
                    Column { x: 28; anchors.verticalCenter: parent.verticalCenter
                             Text { text: ClipSettings.appName(modelData); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                             Small { text: qsTr("Added by you") } }
                    Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Remove"); color: page.c.accent
                           font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                           MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor
                                       onClicked: page.set("clip.exclude", page.excluded.filter((x) => x !== modelData).join(",")) }
                           Accessible.role: Accessible.Button; Accessible.name: qsTr("Remove %1").arg(ClipSettings.appName(modelData)) }
                }
            }
            Item {
                width: parent.width; height: 32
                Text { anchors.verticalCenter: parent.verticalCenter; text: "+"; color: page.c.accent; font.pixelSize: Theme.fs(16) }
                Column { x: 28; anchors.verticalCenter: parent.verticalCenter
                         Text { text: qsTr("Add an app…"); color: page.c.accent; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                         Small { text: qsTr("Its copies paste as usual, never kept") } }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: if (page.host) page.host.picker.open(qsTr("Never keep copies from"), ClipSettings.appChoices().filter((a) => page.excluded.indexOf(a.value) < 0), "",
                                                                            (v) => page.set("clip.exclude", page.excluded.concat([v]).join(","))) }
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Add an app whose copies are never kept")
            }
            Rectangle {
                width: parent.width; height: secretCol.implicitHeight + 16
                radius: page.c.itemRadius
                color: page.c.mono ? page.c.bg : Paint.alpha("#22C55E", 0.1)
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                Column {
                    id: secretCol
                    x: 10; y: 8; width: parent.width - 70
                    Text { text: qsTr("Copies that look secret"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Small { width: parent.width; text: qsTr("Card numbers, private keys, keys for services (ghp_…, sk-…), 6-digit codes: checked here, then dropped") }
                }
                Toggle { anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                         name: qsTr("Never keep copies that look secret")
                         checked: String(page.pref("clip.secretCheck", true)) !== "false"; onToggled: (v) => page.set("clip.secretCheck", v) }
            }
        }
    }

    // ---- Emoji, and the pins ------------------------------------------------------------
    Row {
        width: parent.width
        spacing: 14
        Card {
            width: (parent.width - 14) * 0.62
            padding: 14
            spacing: 10
            Row {
                spacing: 8
                Text { anchors.verticalCenter: parent.verticalCenter; text: "😊"; font.family: "Noto Color Emoji"; font.pixelSize: Theme.fs(20) }
                Head { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Emoji and symbols") }
                Repeater { model: ["Super", "."]
                           delegate: Rectangle { required property string modelData; anchors.verticalCenter: parent.verticalCenter
                                                 width: kText.implicitWidth + 10; height: 18; radius: page.c.square ? 0 : 4
                                                 color: page.c.mono ? page.c.bg : page.c.fieldBg; border.width: 1; border.color: page.c.cardBorder
                                                 Text { id: kText; anchors.centerIn: parent; text: parent.modelData; color: page.c.text; font.family: page.t.font
                                                        font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold } } }
            }
            Item {
                width: parent.width; height: 26
                Row {
                    spacing: 6
                    Small { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Skin tone") }
                    Repeater {
                        model: ["#FFC83D", "#F7DECE", "#F3D2A2", "#D5AB88", "#AF7E57", "#7C533E"]
                        delegate: Rectangle {
                            id: tone
                            required property string modelData
                            required property int index
                            readonly property bool sel: Number(page.pref("emoji.tone", 0)) === index
                            // (the emoji picker's own words: a bare "Light" is the light of a lamp in many languages)
                            readonly property string toneName: [qsTr("No skin tone"), qsTr("Light skin tone"), qsTr("Medium-light skin tone"), qsTr("Medium skin tone"),
                                                                qsTr("Medium-dark skin tone"), qsTr("Dark skin tone")][index]
                            anchors.verticalCenter: parent.verticalCenter
                            width: 18; height: 18; radius: 9; color: modelData
                            border.width: sel ? 2 : 1; border.color: sel ? (page.c.mono ? page.c.text : page.c.accent) : Qt.rgba(0, 0, 0, 0.15)
                            MouseArea { id: toneMouse; anchors.fill: parent; anchors.margins: -2; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.set("emoji.tone", parent.index) }
                            HoverTip { target: tone; hovered: toneMouse.containsMouse; text: tone.toneName }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: toneName
                            Accessible.checked: sel
                        }
                    }
                }
                Row {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Repeater { model: ClipSettings.recentEmoji.slice(0, 6)
                               delegate: Text { required property var modelData; text: modelData.e; font.family: "Noto Color Emoji"; font.pixelSize: Theme.fs(16) } }
                }
            }
            Row {
                anchors.right: parent.right
                spacing: 4
                Small { text: qsTr("Recent ·") }
                Text { text: qsTr("Clear"); color: page.c.accent; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                       MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: ClipSettings.clearRecentEmoji() }
                       Accessible.role: Accessible.Button; Accessible.name: qsTr("Clear recent emoji") }
            }
        }
        Card {
            width: (parent.width - 14) * 0.38
            padding: 14
            spacing: 8
            Row { spacing: 6
                  Text { text: "📌"; font.pixelSize: Theme.fs(13) }
                  Head { text: qsTr("%1 pinned copies").arg(ClipSettings.pinned) } }
            Small { width: parent.width; text: qsTr("Saved on this computer, locked with your login password.") }
            Row {
                spacing: 8
                PushButton { text: qsTr("🗑 Clear history"); fontSize: 12; onClicked: ClipSettings.clear() }
                PushButton { visible: ClipSettings.pinned > 0; text: qsTr("Unpin all"); fontSize: 12; onClicked: ClipSettings.clearPins() }
            }
        }
    }
}
