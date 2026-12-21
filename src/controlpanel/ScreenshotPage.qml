import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Control Panel › Screenshot & Recording (the canvas board "Screen
// recording", step Settings): where pictures go and how they're saved, how
// recordings are made, the shortcuts, and which apps may see the screen. The
// settings are the Screenshot app's own (screenshot.json), so a change here
// applies to the next shot, and a change made in the app shows here at once.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var s: Screenshots.settings
    readonly property bool wide: width >= 720

    function apply(key, value) {
        const why = Screenshots.set(key, value)
        if (why && page.host) page.host.toast(why)
    }
    function pickFolder() {
        page.host.picker.open(qsTr("Save pictures in"), Screenshots.folders(), s.saveFolder, (v) => page.apply("saveFolder", v))
    }

    // A card's heading, as on Displays
    component CardTitle: Item {
        property alias text: label.text
        width: parent ? parent.width : 0
        height: 38
        Text {
            id: label
            x: 16; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 32; elide: Text.ElideRight
            color: page.c.text
            font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
    }
    component SwitchRow: SettingRow {
        id: sw
        property string key
        Toggle { name: sw.title; checked: page.s[sw.key] === true; onToggled: (on) => page.apply(sw.key, on) }
    }
    // A key as it's printed on the keyboard
    component KeyCap: Rectangle {
        property alias text: capText.text
        width: capText.implicitWidth + 14
        height: 22
        radius: page.c.square ? 0 : 5
        color: page.c.sBg
        border.width: 1
        border.color: page.c.sBorder
        Text {
            id: capText
            anchors.centerIn: parent
            color: page.c.sText
            font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium
        }
    }

    // Two columns when there's room, as on the board; one on a narrow window
    Item {
        width: parent.width
        height: page.wide ? Math.max(leftCol.height, rightCol.height) : leftCol.height + 14 + rightCol.height
        Column {
            id: leftCol
            width: page.wide ? (parent.width - 16) / 2 : parent.width
            spacing: 14

            // ---- Pictures ----
            Card {
                width: parent.width
                CardTitle { text: qsTr("Pictures") }
                SettingRow {
                    title: qsTr("Save to")
                    PushButton {
                        fontSize: 12; padding: 10
                        text: Screenshots.saveFolderText
                        onClicked: page.pickFolder()
                    }
                }
                SettingRow {
                    title: qsTr("Format")
                    Segmented {
                        options: [{ label: "PNG", value: "png" }, { label: "JPEG", value: "jpeg" }, { label: "WebP", value: "webp" }]
                        current: page.s.format
                        onPicked: (v) => page.apply("format", v)
                    }
                }
                SwitchRow { key: "copyToo"; title: qsTr("Copy to the clipboard too") }
                SwitchRow { key: "thumbnail"; title: qsTr("Show the thumbnail") }
                SwitchRow { key: "shutterSound"; title: qsTr("Shutter sound") }
                SwitchRow { key: "pointer"; title: qsTr("Include the pointer") }
                SwitchRow { key: "windowShadow"; title: qsTr("Window shadow"); divider: false }
            }

            // ---- Recordings ----
            Card {
                width: parent.width
                CardTitle { text: qsTr("Recordings") }
                SettingRow {
                    title: qsTr("Format")
                    subtitle: page.s.recordFormat === "webm" ? qsTr("WebM is open, but not every phone plays it.") : qsTr("MP4 plays on every computer and phone.")
                    Segmented {
                        options: [{ label: "MP4", value: "mp4" }, { label: "WebM", value: "webm" }]
                        current: page.s.recordFormat
                        onPicked: (v) => page.apply("recordFormat", v)
                    }
                }
                SettingRow {
                    title: qsTr("Frames per second")
                    Segmented {
                        options: [{ label: "30", value: 30 }, { label: "60", value: 60 }]
                        current: page.s.fps
                        onPicked: (v) => page.apply("fps", v)
                    }
                }
                SwitchRow { key: "showClicks"; title: qsTr("Show clicks") }
                SwitchRow { key: "microphone"; title: qsTr("Microphone") }
                SwitchRow { key: "appSound"; title: qsTr("Sound from apps"); divider: false }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Recordings go to Videos › Screen recordings.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
        }

        Column {
            id: rightCol
            x: page.wide ? leftCol.width + 16 : 0
            y: page.wide ? 0 : leftCol.height + 14
            width: leftCol.width
            spacing: 14

            // ---- Shortcuts (fixed for now: /etc/zirah/wayfire.ini) ----
            Card {
                width: parent.width
                CardTitle { text: qsTr("Shortcuts") }
                Repeater {
                    model: [
                        { label: qsTr("Capture bar"), keys: [qsTr("Print Screen"), "Super+Shift+S"] },
                        { label: qsTr("Area"), keys: [qsTr("Shift+Print Screen")] },
                        { label: qsTr("Window"), keys: [qsTr("Alt+Print Screen")] },
                        { label: qsTr("Record"), keys: ["Super+Shift+R"] },
                        { label: qsTr("Colour picker"), keys: ["Super+Shift+C"] }
                    ]
                    delegate: Item {
                        id: keyRow
                        required property var modelData
                        width: parent.width
                        height: 40
                        Text {
                            x: 16; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 32 - caps.width - 8; elide: Text.ElideRight
                            text: keyRow.modelData.label
                            color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                        }
                        Row {
                            id: caps
                            anchors.right: parent.right; anchors.rightMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Repeater {
                                model: keyRow.modelData.keys
                                delegate: Row {
                                    required property string modelData
                                    required property int index
                                    spacing: 8
                                    Text { visible: index > 0; anchors.verticalCenter: parent.verticalCenter; text: qsTr("or"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                                    KeyCap { text: modelData }
                                }
                            }
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
                    }
                }
                Text {
                    x: 16; width: parent.width - 32
                    topPadding: 10; bottomPadding: 12
                    wrapMode: Text.Wrap
                    text: qsTr("Hold Ctrl as well to copy the picture without saving it (capture bar, area and window).")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            // ---- Apps that can see your screen ----
            Card {
                width: parent.width
                CardTitle { text: qsTr("Apps that can see your screen") }
                Text {
                    visible: Screenshots.apps.length === 0
                    x: 16; width: parent.width - 32
                    topPadding: 12; bottomPadding: 4
                    wrapMode: Text.Wrap
                    text: qsTr("No app has asked to see your screen yet.")
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13)
                }
                Repeater {
                    model: Screenshots.apps
                    delegate: Item {
                        id: appRow
                        required property var modelData
                        width: parent.width
                        height: 52
                        AppIcon {
                            x: 16; anchors.verticalCenter: parent.verticalCenter
                            size: 28
                            radius: page.c.square ? 0 : 7
                            appId: appRow.modelData.id
                            icon: appRow.modelData.icon
                        }
                        Column {
                            x: 16 + 28 + 10
                            width: parent.width - x - rule.width - 16 - 10
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 1
                            Text { width: parent.width; elide: Text.ElideRight; text: appRow.modelData.name
                                   color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                            Text { width: parent.width; elide: Text.ElideRight
                                   text: appRow.modelData.rule === "allow" ? qsTr("Doesn’t ask first") : qsTr("Asks each time")
                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        }
                        Dropdown {
                            id: rule
                            anchors.right: parent.right; anchors.rightMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            width: 150; fontSize: 12
                            menu: page.host ? page.host.menu : null
                            options: [{ value: "ask", label: qsTr("Ask every time") }, { value: "allow", label: qsTr("Always allow") },
                                      { value: "forget", label: qsTr("Forget this app") }]
                            current: appRow.modelData.rule
                            onPicked: (v) => {
                                const why = Screenshots.setRule(appRow.modelData.id, v)
                                if (why && page.host) page.host.toast(why)
                            }
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
                    }
                }
                Text {
                    x: 16; width: parent.width - 32
                    topPadding: 10; bottomPadding: 12
                    wrapMode: Text.Wrap; lineHeight: 1.15
                    text: qsTr("No app can read the screen on its own: each one asks, and you pick what it sees. Passwords and other protected windows are never shown to them, and the red light in the top bar shows while one sees the screen.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }
}
