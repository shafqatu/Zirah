import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint
import "DiaryLook.js" as Look

// Diary settings (the board LockerDiary, "Settings"): what's written down, for
// how long, the room the ways back take, and the apps left out. Writing down
// less, leaving an app out and clearing ask for the person's own password:
// nobody at an unlocked computer can make the diary look away unseen.
Column {
    id: view
    property var owner
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tone: AiPaint.tones(t, c)
    readonly property bool wide: width / Theme.textScale > 640
    readonly property var d: Diary.settings
    readonly property bool loaded: d.days !== undefined
    readonly property var leftOut: d.leftOutNames || []
    Component.onCompleted: { Diary.readSettings(); Diary.readApps() }

    component Words: Text {
        textFormat: Text.PlainText
        color: view.c.text
        font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        wrapMode: Text.Wrap
    }
    component Heading: Item {
        property alias text: headWords.text
        property alias sub: subWords.text
        width: parent.width; height: subWords.y + (subWords.visible ? subWords.implicitHeight : -2) + 12
        Words { id: headWords; x: 16; y: 13; width: parent.width - 32; font.pixelSize: Theme.fs(14); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        Words { id: subWords; visible: text !== ""; x: 16; y: headWords.y + headWords.implicitHeight + 2; width: parent.width - 32; color: view.c.muted; font.pixelSize: Theme.fs(12) }
    }
    function change(o) { Diary.set(o) }
    function pick() {
        const gone = leftOut.map((a) => a.key)
        const list = Diary.apps.filter((a) => gone.indexOf(a.key) < 0).map((a) => ({ value: a.key, label: a.name, sub: Look.kindWords(a) }))
        if (list.length === 0) { if (owner.host) owner.host.toast(qsTr("There’s no other app in a locker.")); return }
        owner.host.picker.open(qsTr("Leave an app out"), list, undefined, (key) => view.change({ leftOut: gone.concat([key]) }))
    }

    DiaryCrumbs {
        owner: view.owner
        deeper: true
        title: qsTr("Diary settings")
        sub: qsTr("On for every app in a locker. Kept on this computer, for your account only.")
    }

    Grid {
        id: two
        width: parent.width
        columns: view.wide ? 2 : 1
        spacing: 12
        readonly property real each: view.wide ? (width - 12) / 2 : width
        // ---- what's written down
        Card {
            id: writes
            width: two.each
            Heading { text: qsTr("What’s written down"); sub: qsTr("Turning one off asks for your password.") }
            Repeater {
                model: [{ id: "files", k: "file", label: qsTr("Files it opened"), say: qsTr("“Opened Budget 2027.ods in Documents”") },
                        { id: "sites", k: "net", label: qsTr("Sites it reached"), say: qsTr("“Reached tinytasks.example, 48 KB”") },
                        { id: "devices", k: "mic", label: qsTr("Camera and microphone"), say: qsTr("“Used the microphone for 40 seconds”") },
                        { id: "passwords", k: "key", label: qsTr("When it asked for your password"), say: qsTr("“Asked to start at sign-in. You said no”") }]
                delegate: Item {
                    id: what
                    required property var modelData
                    readonly property var k: Look.kind(modelData.k, view.t, view.c)
                    width: parent.width; height: Math.max(56, whatTexts.implicitHeight + 18)
                    Rectangle { width: parent.width; height: 1; color: view.c.divider }
                    Rectangle {
                        id: whatIcon
                        x: 16; anchors.verticalCenter: parent.verticalCenter; width: 30; height: 30; radius: view.c.square ? 0 : 7
                        color: what.k.soft; border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; path: what.k.d; color: what.k.ink }
                    }
                    Column {
                        id: whatTexts
                        anchors.left: whatIcon.right; anchors.leftMargin: 12; anchors.right: whatSwitch.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Words { width: parent.width; text: what.modelData.label; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Words { width: parent.width; text: what.modelData.say; color: view.c.muted; font.pixelSize: Theme.fs(12) }
                    }
                    Toggle {
                        id: whatSwitch
                        anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                        name: what.modelData.label
                        enabled: view.loaded && !Diary.busy
                        checked: view.d[what.modelData.id] === true
                        onToggled: (on) => { const o = {}; o[what.modelData.id] = on; view.change(o) }
                    }
                }
            }
        }
        // ---- who can read it
        Card {
            width: two.each
            height: view.wide ? Math.max(implicitHeight, writes.implicitHeight) : implicitHeight
            Heading { text: qsTr("Who can read it") }
            Repeater {
                model: [{ who: qsTr("You, signed in here"), say: qsTr("Yes"), tone: "ok", d: "M12 4a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M5 20a7 7 0 0 1 14 0" },
                        { who: qsTr("The other people on this computer"), say: qsTr("No, each has their own"), tone: "none", d: "M9 5a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7z M3 19a6 6 0 0 1 12 0 M16 6a3 3 0 0 1 0 6 M18 14.5a5.5 5.5 0 0 1 3 4.5" },
                        { who: qsTr("Apps"), say: qsTr("No, not even their own page"), tone: "none", d: Look.icons.win },
                        { who: qsTr("The internet"), say: qsTr("No, it never leaves here"), tone: "none", d: Look.icons.globe }]
                delegate: Item {
                    id: reader
                    required property var modelData
                    width: parent.width; height: Math.max(48, readerTexts.implicitHeight + 16)
                    Rectangle { width: parent.width; height: 1; color: view.c.divider }
                    PathIcon { id: readerIcon; x: 18; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 1.8; path: reader.modelData.d; color: reader.modelData.tone === "ok" ? view.tone.ok.ink : view.c.muted }
                    Column {
                        id: readerTexts
                        anchors.left: readerIcon.right; anchors.leftMargin: 14; anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                        Words { width: parent.width; text: reader.modelData.who; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Words { width: parent.width; text: reader.modelData.say; color: reader.modelData.tone === "ok" ? view.tone.ok.ink : view.c.muted; font.pixelSize: Theme.fs(12) }
                    }
                }
            }
        }
    }

    // ---- for how long
    Card {
        width: parent.width
        SettingRow {
            title: qsTr("Keep the diary for")
            subtitle: qsTr("Older days are erased every night")
            Segmented { enabled: view.loaded && !Diary.busy; current: view.d.days; options: [7, 30, 90].map((n) => ({ label: Say.digits(qsTr("%n days", "", n)), value: n })); onPicked: (v) => view.change({ days: v }) }
        }
        SettingRow {
            title: qsTr("Keep a way back for")
            subtitle: qsTr("One for each day an app was used, and one before each update")
            Segmented { enabled: view.loaded && !Diary.busy; current: view.d.wayDays; options: [3, 7, 14].map((n) => ({ label: Say.digits(qsTr("%n days", "", n)), value: n })); onPicked: (v) => view.change({ wayDays: v }) }
        }
        Item {
            id: room
            readonly property real most: Number(view.d.roomMost) || 10e9
            readonly property real used: Number(view.d.roomUsed) || 0
            readonly property var hues: ["#EA580C", "#2563EB", "#0F766E", "#64748B"]
            // Three by name, the rest together
            readonly property var parts: {
                const all = (view.d.room || []).slice().sort((a, b) => b.bytes - a.bytes), out = all.slice(0, 3)
                const rest = all.slice(3)
                if (rest.length === 1) out.push(rest[0])
                else if (rest.length > 1) out.push({ name: qsTr("%n more", "", rest.length), bytes: rest.reduce((n, x) => n + x.bytes, 0) })
                return out
            }
            function fill(i) { return view.c.mono ? (i % 2 ? view.c.bg : view.c.text) : view.t.dark ? Paint.mix(hues[i], "#FFFFFF", 0.2) : Qt.color(hues[i]) }
            width: parent.width; height: roomCol.implicitHeight + 28
            Column {
                id: roomCol
                x: 16; y: 14; width: parent.width - 32
                spacing: 9
                Item {
                    width: parent.width; height: Math.max(roomName.implicitHeight, roomSum.implicitHeight)
                    Words { id: roomName; width: parent.width - roomSum.width - 12; text: qsTr("Room the ways back take"); font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                    Words { id: roomSum; width: Math.min(implicitWidth, parent.width * 0.62); anchors.right: parent.right; horizontalAlignment: Text.AlignRight; color: view.c.muted; font.pixelSize: Theme.fs(12)
                            text: room.used > 0 ? qsTr("%1 of at most %2 · only what changed is kept").arg(Diary.sizeWords(room.used)).arg(Diary.sizeWords(room.most)) : qsTr("None yet, at most %1").arg(Diary.sizeWords(room.most)) }
                }
                Rectangle {
                    width: parent.width; height: 14
                    radius: view.c.square ? 0 : 5
                    color: view.c.mono ? view.c.bg : view.tone.none.soft
                    border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                    clip: true
                    Row {
                        anchors.fill: parent
                        Repeater {
                            model: room.parts
                            delegate: Rectangle { required property var modelData; required property int index; width: Math.max(3, modelData.bytes / room.most * parent.width); height: 14; color: room.fill(index); border.width: view.c.mono ? 1 : 0; border.color: view.c.text; radius: view.c.square ? 0 : index === 0 ? 5 : 0 }
                        }
                    }
                }
                Flow {
                    width: parent.width
                    spacing: 16
                    visible: room.parts.length > 0
                    Repeater {
                        model: room.parts
                        delegate: Row {
                            required property var modelData
                            required property int index
                            spacing: 6
                            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: view.c.square ? 0 : 3; color: room.fill(parent.index); border.width: view.c.mono ? 1 : 0; border.color: view.c.text }
                            Words { wrapMode: Text.NoWrap; text: qsTr("%1, %2").arg(parent.modelData.name).arg(Diary.sizeWords(parent.modelData.bytes)); color: view.c.muted; font.pixelSize: Theme.fs(12) }
                        }
                    }
                }
            }
        }
    }

    // ---- left out, and cleared
    Card {
        width: parent.width
        Item {
            width: parent.width; height: outCol.implicitHeight + 28
            Column {
                id: outCol
                x: 16; y: 14; width: parent.width - 32
                spacing: 10
                Column {
                    width: parent.width; spacing: 2
                    Words { width: parent.width; text: qsTr("Leave out"); font.pixelSize: Theme.fs(14); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
                    Words { width: parent.width; text: qsTr("Nothing is written down for these, and no ways back are kept"); color: view.c.muted; font.pixelSize: Theme.fs(12) }
                }
                Flow {
                    width: parent.width
                    spacing: 8
                    Repeater {
                        model: view.leftOut
                        delegate: Rectangle {
                            id: chip
                            required property var modelData
                            width: chipRow.implicitWidth + 18; height: 32
                            radius: view.c.square ? 0 : 16
                            color: view.c.mono ? view.c.bg : view.tone.none.soft
                            border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                            Row {
                                id: chipRow
                                anchors.centerIn: parent
                                spacing: 7
                                DiaryIcon { anchors.verticalCenter: parent.verticalCenter; size: 18; app: chip.modelData }
                                Words { anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.NoWrap; text: chip.modelData.name; font.weight: Font.Medium }
                                PathIcon {
                                    anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.4; path: Look.icons.cross
                                    color: offMouse.containsMouse ? view.c.text : view.c.muted
                                    Accessible.role: Accessible.Button; Accessible.name: qsTr("Write %1 down again").arg(chip.modelData.name)
                                    MouseArea { id: offMouse; anchors.fill: parent; anchors.margins: -7; hoverEnabled: true; enabled: !Diary.busy; cursorShape: Qt.PointingHandCursor; onClicked: view.change({ leftOut: view.leftOut.map((a) => a.key).filter((k) => k !== chip.modelData.key) }) }
                                    HoverTip { target: offMouse; hovered: offMouse.containsMouse; text: qsTr("Remove") }
                                }
                            }
                        }
                    }
                    PushButton { text: qsTr("Add an app…"); fontSize: 12.5; enabled: view.loaded && !Diary.busy; onClicked: view.pick() }
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: view.c.divider }
        SettingRow {
            divider: false
            title: qsTr("Clear the diary")
            subtitle: qsTr("Forgets what every app did. The ways back stay.")
            PushButton {
                danger: true
                text: qsTr("Clear the diary…")
                enabled: view.loaded && !Diary.busy
                onClicked: view.owner.host.confirm.ask(qsTr("Clear the whole diary?"), qsTr("What every app did is forgotten for good, on every day. The ways back stay."), qsTr("Clear"), () => Diary.clear(""))
            }
        }
    }
}
