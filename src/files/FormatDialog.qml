import QtQuick
import Ferrix.Ui
import Ferrix.Files

// Formatting a drive: what it erases (the whole drive, its other parts too),
// its new name, and what it should work with, put the way people think of
// it: everything (exFAT), older devices (FAT) or Linux only (ext4). While
// it works, a bar runs and nothing can be pressed; a failure stays here
// to read. FileOps.format does it (fileops-drives.cpp).
Item {
    id: dialog
    anchors.fill: parent
    visible: false
    z: 110
    property var drive: ({})
    property string type: "exfat"
    property bool working: false
    property string error: ""
    property bool protect: false
    readonly property string passwordProblem: !protect ? ""
        : pass1.text.length < 8 ? qsTr("Use at least 8 characters.")
        : pass2.text !== pass1.text ? qsTr("The two passwords aren’t the same.") : ""
    signal closed()
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0

    readonly property var choices: [
        { type: "exfat", title: qsTr("Everything"), fs: "exFAT", max: 15,
          body: qsTr("Windows, Mac and Linux, and most TVs and cameras. Files of any size."),
          icon: "M3 12h18 M12 3a14 14 0 0 1 0 18 M12 3a14 14 0 0 0 0 18 M12 3a9 9 0 1 0 0.01 0z", hue: "#2563EB" },
        { type: "vfat", title: qsTr("Older devices"), fs: "FAT", max: 11,
          body: qsTr("Almost anything, even an old car radio. No file can be bigger than 4 GB."),
          icon: "M12 7v5l3 2 M12 3a9 9 0 1 0 0.01 0z", hue: "#D97706" },
        { type: "ext4", title: qsTr("Linux only"), fs: "ext4", max: 16,
          body: qsTr("Ferrix and other Linux computers. Keeps who owns each file."),
          icon: "M4 5h16v14H4z M7.5 10l2.5 2l-2.5 2 M12 15h4", hue: "#0D9488" }
    ]
    readonly property var choice: choices.find(c => c.type === type) || choices[0]

    function ask(d) {
        drive = d
        type = "exfat"
        working = false
        error = ""
        nameField.text = d.label || qsTr("USB Drive")
        protect = false
        pass1.text = ""; pass2.text = ""
        visible = true
        nameField.input.forceActiveFocus()
        nameField.input.selectAll()
    }
    function close() { if (working) return; visible = false; closed() }
    function start() {
        if (working) return
        error = ""
        if (protect && passwordProblem) { error = passwordProblem; return }
        const why = FileOps.format(drive.key, type, nameField.text, protect ? pass1.text : "")
        pass1.text = ""; pass2.text = ""
        if (why) { error = why; return }
        working = true
    }
    // FileOps.formatted: done (Files opens the drive), or why not, shown here
    function finished(message, ok) {
        if (!visible || !working) return
        working = false
        if (ok) { visible = false; closed() }
        else error = message
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(500, dialog.width - 40)
        height: col.implicitHeight + 44
        focus: true
        Keys.onEscapePressed: dialog.close()
        Keys.onUpPressed: if (!dialog.working) dialog.type = dialog.choices[(dialog.choices.indexOf(dialog.choice) + 2) % 3].type
        Keys.onDownPressed: if (!dialog.working) dialog.type = dialog.choices[(dialog.choices.indexOf(dialog.choice) + 1) % 3].type
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text

        Column {
            id: col
            x: 22; y: 22
            width: parent.width - 44
            spacing: 14

            // ---- which drive ----
            Row {
                width: parent.width
                spacing: 12
                Item {
                    width: 46; height: 46
                    FileIcon { anchors.centerIn: parent; kind: "drive"; scale: 0.82 }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 58
                    spacing: 3
                    Text {
                        id: title
                        width: parent.width
                        text: dialog.drive.state === "blank" ? qsTr("Format this drive?") : qsTr("Format “%1”?").arg(dialog.drive.name || "")
                        elide: Text.ElideRight
                        color: dialog.t.text
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        visible: text !== ""
                        text: dialog.drive.driveText || dialog.drive.totalText || ""
                        elide: Text.ElideRight
                        color: dialog.t.muted
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }

            // ---- what it erases, or how it's going ----
            Rectangle {
                id: band
                width: parent.width
                height: bandColumn.implicitHeight + 20
                radius: dialog.square ? 0 : 10
                readonly property color hue: dialog.error !== "" ? dialog.t.danger : (dialog.working ? dialog.t.accent : dialog.t.warnDot)
                color: dialog.mono ? "transparent" : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, dialog.t.dark ? 0.16 : 0.12)
                border.width: 1
                border.color: dialog.mono ? dialog.t.text : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, 0.45)
                PathIcon {
                    x: 12; y: 11
                    size: 18; lineWidth: 1.9
                    visible: !dialog.working
                    path: "M12 3.5l9.5 16.5h-19z M12 10v4.5 M12 17.4v.2"
                    color: dialog.mono ? dialog.t.text : band.hue
                }
                Column {
                    id: bandColumn
                    x: dialog.working ? 12 : 40; y: 10
                    width: parent.width - x - 12
                    spacing: 6
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        color: dialog.t.text
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        text: dialog.error !== "" ? dialog.error
                            : dialog.working ? qsTr("Formatting “%1”… Don’t take it out.").arg(nameField.text || dialog.drive.name)
                            : qsTr("Everything on the drive is erased. This can’t be undone.")
                    }
                    Text {
                        width: parent.width
                        visible: text !== "" && !dialog.working && dialog.error === ""
                        wrapMode: Text.Wrap
                        color: dialog.t.muted
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
                        text: (dialog.drive.others || []).length === 0 ? ""
                            : (dialog.drive.others.length === 1 ? qsTr("That includes its other part, %1.").arg(dialog.drive.others[0])
                                                                : qsTr("That includes its other parts: %1.").arg(dialog.drive.others.join(", ")))
                    }
                    // A bar that runs while it works (still with less motion)
                    Rectangle {
                        visible: dialog.working
                        width: parent.width; height: 4
                        radius: dialog.square ? 0 : 2
                        color: dialog.mono ? "transparent" : Qt.rgba(Qt.color(dialog.t.accent).r, Qt.color(dialog.t.accent).g, Qt.color(dialog.t.accent).b, 0.22)
                        border.width: dialog.mono ? 1 : 0
                        border.color: dialog.t.text
                        clip: true
                        Rectangle {
                            id: runner
                            width: parent.width * (Theme.reduceMotion ? 1 : 0.3); height: parent.height
                            radius: parent.radius
                            color: dialog.mono ? dialog.t.text : dialog.t.accent
                            opacity: Theme.reduceMotion ? 0.6 : 1
                            NumberAnimation on x {
                                running: dialog.working && !Theme.reduceMotion
                                from: -runner.width; to: runner.parent.width
                                duration: Theme.durRun; loops: Animation.Infinite
                                easing.type: Easing.InOutQuad
                            }
                        }
                    }
                }
            }

            // ---- its new name ----
            Column {
                width: parent.width
                spacing: 6
                opacity: dialog.working ? 0.5 : 1
                Text {
                    text: qsTr("Name")
                    color: dialog.t.muted
                    font.family: dialog.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                Field {
                    id: nameField
                    width: parent.width
                    height: Math.max(32, Theme.fs(13) + 18)
                    name: qsTr("Name")
                    placeholder: qsTr("A name for the drive")
                    enabled: !dialog.working
                    input.maximumLength: dialog.choice.max
                    input.font.capitalization: dialog.type === "vfat" ? Font.AllUppercase : Font.MixedCase
                    onAccepted: dialog.start()
                }
            }

            // ---- what it works with ----
            Column {
                width: parent.width
                spacing: 6
                opacity: dialog.working ? 0.5 : 1
                Text {
                    text: qsTr("Works with")
                    color: dialog.t.muted
                    font.family: dialog.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                Repeater {
                    model: dialog.choices
                    delegate: Rectangle {
                        id: option
                        required property var modelData
                        required property int index
                        readonly property bool chosen: dialog.type === modelData.type
                        readonly property color hue: dialog.mono ? dialog.t.text : modelData.hue
                        width: parent.width
                        height: optionText.implicitHeight + 18
                        radius: dialog.square ? 0 : 10
                        color: dialog.mono ? (chosen ? Qt.rgba(0, 0, 0, 0.06) : "transparent")
                             : chosen ? Qt.rgba(Qt.color(dialog.t.accent).r, Qt.color(dialog.t.accent).g, Qt.color(dialog.t.accent).b, dialog.t.dark ? 0.2 : 0.1)
                             : optionMouse.containsMouse ? dialog.t.hover
                             : (dialog.t.dark ? Qt.rgba(1, 1, 1, 0.04) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.025))
                        border.width: chosen ? 2 : 1
                        border.color: chosen ? (dialog.mono ? dialog.t.text : dialog.t.accent) : dialog.t.divider
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.title + ", " + modelData.fs
                        Accessible.description: modelData.body
                        Accessible.checked: chosen
                        // the radio
                        Rectangle {
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            width: 18; height: 18; radius: 9
                            color: "transparent"
                            border.width: option.chosen ? 5 : 1.5
                            border.color: option.chosen ? (dialog.mono ? dialog.t.text : dialog.t.accent) : dialog.t.muted
                        }
                        // its picture, in its own colour
                        Rectangle {
                            x: 40; anchors.verticalCenter: parent.verticalCenter
                            width: 30; height: 30
                            radius: dialog.square ? 0 : 8
                            color: dialog.mono ? "transparent" : Qt.rgba(Qt.color(option.hue).r, Qt.color(option.hue).g, Qt.color(option.hue).b, dialog.t.dark ? 0.24 : 0.13)
                            border.width: dialog.mono ? 1 : 0
                            border.color: dialog.t.text
                            PathIcon {
                                anchors.centerIn: parent
                                size: 17; lineWidth: 1.8
                                path: option.modelData.icon
                                color: dialog.mono ? dialog.t.text : (dialog.t.dark ? Qt.lighter(option.hue, 1.5) : option.hue)
                            }
                        }
                        Column {
                            id: optionText
                            x: 82; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - 12
                            spacing: 2
                            Row {
                                spacing: 8
                                Text {
                                    text: option.modelData.title
                                    color: dialog.t.text
                                    font.family: dialog.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                                }
                                Text {
                                    anchors.baseline: parent.children[0].baseline
                                    text: option.modelData.fs
                                    color: dialog.t.muted
                                    font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
                                }
                                Text {
                                    visible: option.index === 0
                                    anchors.baseline: parent.children[0].baseline
                                    text: qsTr("· Recommended")
                                    color: dialog.mono ? dialog.t.text : dialog.t.accent
                                    font.family: dialog.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                }
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: option.modelData.body
                                color: dialog.t.muted
                                font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
                            }
                        }
                        MouseArea {
                            id: optionMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: !dialog.working
                            onClicked: dialog.type = option.modelData.type
                        }
                    }
                }
            }

            // ---- a password ----
            Column {
                width: parent.width
                spacing: 8
                opacity: dialog.working ? 0.5 : 1
                Row {
                    width: parent.width
                    spacing: 10
                    Toggle {
                        id: protectToggle
                        anchors.verticalCenter: parent.verticalCenter
                        checked: dialog.protect
                        enabled: !dialog.working
                        onToggled: (on) => dialog.protect = on
                    }
                    Column {
                        width: parent.width - protectToggle.width - 10
                        spacing: 2
                        Text {
                            text: qsTr("Protect with a password")
                            color: dialog.t.text
                            font.family: dialog.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: qsTr("Everything on it is encrypted. Ferrix and other Linux computers ask for the password; Windows and Mac can’t open it.")
                            color: dialog.t.muted
                            font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                Row {
                    visible: dialog.protect
                    width: parent.width
                    spacing: 8
                    Field {
                        id: pass1
                        width: (parent.width - 8) / 2
                        height: Math.max(32, Theme.fs(13) + 18)
                        name: qsTr("Password"); placeholder: qsTr("Password")
                        enabled: !dialog.working
                        input.echoMode: TextInput.Password
                        onAccepted: pass2.input.forceActiveFocus()
                    }
                    Field {
                        id: pass2
                        width: (parent.width - 8) / 2
                        height: Math.max(32, Theme.fs(13) + 18)
                        name: qsTr("Password again"); placeholder: qsTr("Again, to be sure")
                        enabled: !dialog.working
                        warn: pass2.text !== "" && pass2.text !== pass1.text
                        input.echoMode: TextInput.Password
                        onAccepted: dialog.start()
                    }
                }
                Text {
                    visible: dialog.protect && (pass1.text !== "" || pass2.text !== "") && dialog.passwordProblem !== ""
                    text: dialog.passwordProblem
                    color: dialog.mono ? dialog.t.text : dialog.t.danger
                    font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    visible: dialog.protect && dialog.passwordProblem === ""
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: qsTr("Keep the password somewhere safe: without it, nothing on the drive can be read.")
                    color: dialog.t.muted
                    font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            // ---- buttons ----
            Item {
                width: parent.width
                height: buttons.height + 4
                Row {
                    id: buttons
                    anchors.right: parent.right; anchors.bottom: parent.bottom
                    spacing: 8
                    FButton { text: qsTr("Cancel"); enabled: !dialog.working; onClicked: dialog.close() }
                    FButton {
                        text: dialog.working ? qsTr("Formatting…") : qsTr("Erase and Format")
                        danger: true
                        enabled: !dialog.working && (!dialog.protect || dialog.passwordProblem === "")
                        onClicked: dialog.start()
                    }
                }
            }
        }
    }
}
