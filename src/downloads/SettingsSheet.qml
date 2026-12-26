import QtQuick
import Zirah.Ui
import Zirah.Downloads

// Downloads' settings, as on the design's sheet. Changes apply at once.
Sheet {
    id: sheet
    title: qsTr("Downloads settings")
    sheetWidth: 700
    property ContextMenu menu: null
    readonly property var c: Theme.c
    readonly property var s: Downloads.settings

    component Setting: Row {
        id: setting
        property string label: ""
        property string help: ""
        default property alias control: slot.data
        width: parent ? parent.width : 0
        spacing: 14
        topPadding: 8; bottomPadding: 8
        Text { width: 150; text: setting.label; color: sheet.c.text; topPadding: 4; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
        Column {
            width: setting.width - 164
            spacing: 5
            Item { id: slot; width: parent.width; height: childrenRect.height }
            Text { visible: setting.help !== ""; width: parent.width; wrapMode: Text.WordWrap; text: setting.help; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
        }
    }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: sheet.c.divider }
    component SwitchLine: Row {
        id: sl
        property bool checked: false
        property string text: ""
        signal toggled(bool on)
        spacing: 10
        Toggle { checked: sl.checked; name: sl.text; anchors.verticalCenter: parent.verticalCenter; onToggled: (on) => sl.toggled(on) }
        Text { text: sl.text; color: sheet.c.text; anchors.verticalCenter: parent.verticalCenter; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
    }
    component NumberField: Field {
        width: 70
        property real value: 0
        property real low: 0
        property real high: 100
        signal committed(real v)
        text: String(value)
        input.inputMethodHints: Qt.ImhFormattedNumbersOnly
        // Applied as soon as it's a number in range; Enter puts back what applies
        onEdited: {
            const v = parseFloat(text.replace(",", "."))
            if (!isNaN(v) && v >= low && v <= high) committed(v)
        }
        onAccepted: text = String(value)
    }

    Setting {
        label: qsTr("Connections")
        help: sheet.s.autoConnections ? qsTr("Up to 8 per file and 3 files at once. Uses fewer when a site refuses or slows down.")
                                      : qsTr("Some sites block downloads that open too many connections.")
        Column {
            spacing: 8
            Segmented {
                options: [{ value: true, label: qsTr("Automatic") }, { value: false, label: qsTr("Custom") }]
                current: sheet.s.autoConnections
                onPicked: (v) => sheet.s.autoConnections = v
            }
            Row {
                visible: !sheet.s.autoConnections
                spacing: 8
                NumberField { value: sheet.s.perFile; low: 1; high: 16; name: qsTr("Connections per file"); onCommitted: (v) => sheet.s.perFile = Math.round(v) }
                Text { text: qsTr("per file,"); color: sheet.c.text; anchors.verticalCenter: parent.verticalCenter; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
                NumberField { value: sheet.s.filesAtOnce; low: 1; high: 6; name: qsTr("Files at once"); onCommitted: (v) => sheet.s.filesAtOnce = Math.round(v) }
                Text { text: qsTr("files at once"); color: sheet.c.text; anchors.verticalCenter: parent.verticalCenter; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
            }
        }
    }
    Line {}
    Setting {
        label: qsTr("Speed limit")
        help: qsTr("Keeps calls and browsing smooth while big files come in.")
        Row {
            spacing: 10
            SwitchLine { text: qsTr("Limit to"); checked: sheet.s.speedLimit; onToggled: (on) => sheet.s.speedLimit = on }
            NumberField { value: sheet.s.speedLimitMB; low: 0.1; high: 10000; name: qsTr("Megabytes a second"); anchors.verticalCenter: parent.verticalCenter; onCommitted: (v) => sheet.s.speedLimitMB = v }
            Text { text: qsTr("MB/s"); color: sheet.c.text; anchors.verticalCenter: parent.verticalCenter; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
        }
    }
    Line {}
    Setting {
        label: qsTr("Schedule")
        help: qsTr("Set hours: downloads wait for these hours. Start now still works for one file.")
        Column {
            spacing: 8
            Segmented {
                options: [{ value: false, label: qsTr("Any time") }, { value: true, label: qsTr("Set hours") }]
                current: sheet.s.schedule
                onPicked: (v) => sheet.s.schedule = v
            }
            Row {
                visible: sheet.s.schedule
                spacing: 8
                Field { width: 70; text: sheet.s.scheduleFrom; name: qsTr("From"); onEdited: if (/^\d\d:\d\d$/.test(text)) sheet.s.scheduleFrom = text }
                Text { text: qsTr("to"); color: sheet.c.text; anchors.verticalCenter: parent.verticalCenter; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
                Field { width: 70; text: sheet.s.scheduleTo; name: qsTr("To"); onEdited: if (/^\d\d:\d\d$/.test(text)) sheet.s.scheduleTo = text }
            }
        }
    }
    Line {}
    Setting {
        label: qsTr("Metered networks")
        help: qsTr("Phone hotspots and other metered networks: downloads wait, with Download anyway.")
        Segmented {
            options: [{ value: true, label: qsTr("Pause and ask") }, { value: false, label: qsTr("Keep going") }]
            current: sheet.s.pauseOnMetered
            onPicked: (v) => sheet.s.pauseOnMetered = v
        }
    }
    Line {}
    Setting {
        label: qsTr("On battery")
        help: qsTr("Carries on when the computer is plugged in.")
        Row {
            spacing: 10
            SwitchLine { text: qsTr("Pause below"); checked: sheet.s.batteryPause; onToggled: (on) => sheet.s.batteryPause = on }
            NumberField { value: sheet.s.batteryPercent; low: 5; high: 90; name: qsTr("Battery percent"); anchors.verticalCenter: parent.verticalCenter; onCommitted: (v) => sheet.s.batteryPercent = Math.round(v) }
            Text { text: "%"; color: sheet.c.text; anchors.verticalCenter: parent.verticalCenter; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
        }
    }
    Line {}
    Setting {
        label: qsTr("Firefox")
        help: qsTr("Smaller ones stay in Firefox. Downloads from private windows always stay there. Files this big that apps in Linux boxes and store apps save into Downloads are listed and checked too.")
        Row {
            spacing: 10
            SwitchLine { text: qsTr("Take Firefox downloads bigger than"); checked: sheet.s.firefox; onToggled: (on) => sheet.s.firefox = on }
            NumberField { value: sheet.s.firefoxMinMB; low: 1; high: 100000; name: qsTr("Megabytes"); anchors.verticalCenter: parent.verticalCenter; onCommitted: (v) => sheet.s.firefoxMinMB = Math.round(v) }
            Text { text: qsTr("MB"); color: sheet.c.text; anchors.verticalCenter: parent.verticalCenter; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
        }
    }
    Line {}
    Setting {
        label: qsTr("Checksums")
        help: qsTr("From the download page, or a SHA256SUMS file next to the download. You can also paste one.")
        SwitchLine { text: qsTr("Check when the site gives one"); checked: sheet.s.checksums; onToggled: (on) => sheet.s.checksums = on }
    }
    Line {}
    Setting {
        label: qsTr("After a restart")
        help: qsTr("Downloads starts by itself after you log in, only while it has unfinished work.")
        SwitchLine { text: qsTr("Carry on after a restart"); checked: sheet.s.carryOn; onToggled: (on) => sheet.s.carryOn = on }
    }
    Line {}
    Setting {
        label: qsTr("Save to")
        help: qsTr("Files that aren’t finished stay hidden there until they’re complete and checked.")
        Dropdown {
            width: 240
            menu: sheet.menu
            options: Downloads.folderChoices().map(f => ({ value: f.path, label: f.label }))
            current: sheet.s.folderPath
            onPicked: (v) => sheet.s.folder = v
        }
    }
    Item {
        width: parent.width; height: 38
        PushButton {
            id: doneButton
            anchors.right: parent.right; anchors.bottom: parent.bottom; text: qsTr("Done"); primary: true; onClicked: sheet.dismissed()
            HoverHandler { id: doneButtonHover }
            HoverTip { target: doneButton; hovered: doneButtonHover.hovered; text: qsTr("Done") + " (Esc)" }
        }
    }
}
