import QtQuick
import Zirah.Ui
import Zirah.InstallZirah

// Repair's "Make Your files smaller", where Disks' "Make smaller…" sends
// people (Your files only shrinks while it's closed, so from the stick). The
// key opens Your files read-only to see how small it may become; then the
// file system and its partition shrink, and the freed space gets a partition
// of its own at once, so the installed Zirah doesn't grow Your files back
// into it at its next start. That start makes it a place for files with the
// name given here (zirah-parts-helper, before anyone logs in). The key stays
// in this page between the two steps and is cleared when the second starts.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property color orange: "#D97706"
    readonly property var h: Look.hero(orange)
    readonly property var disk: {
        for (const d of (Setup.disks || [])) if (!d.isBootDisk && d.zirah && d.zirah.found) return d
        return null
    }
    readonly property var fx: disk ? disk.zirah : ({})
    property string key: ""
    property bool showKey: false
    property real keepGB: 0
    property string kind: "zirah"
    property string placeName: qsTr("More space")
    readonly property var room: Setup.room || ({})
    readonly property var shrunk: Setup.shrunk || ({})
    readonly property bool measured: room.min !== undefined
    readonly property bool measuring: Setup.runKind === "room" && Setup.running
    readonly property bool mine: Setup.runKind === "shrink"
    readonly property bool running: mine && Setup.running
    readonly property bool done: mine && Setup.finished
    readonly property bool wrongKey: !Setup.running && Setup.errorKind === "wrongkey" && (Setup.runKind === "room" || mine)
    readonly property bool failed: !Setup.running && Setup.error !== "" && !wrongKey && (Setup.runKind === "room" || mine)
    readonly property real lo: Math.ceil((room.min || 0) / 1e9)
    readonly property real hi: Math.floor((room.max || 0) / 1e9)
    readonly property bool canShrink: measured && hi >= lo
    readonly property bool nameTaken: (room.names || []).some(n => n.toLowerCase() === placeName.trim().toLowerCase())
    // A first size: halfway between the smallest it may be and the most it may keep
    // (from room itself: lo and hi may not have caught up when this runs. And never
    // through a local copy of Setup.room: Qt 6.8's compiled QML crashes reading a
    // C++ map's fields that way)
    function firstKeep() {
        if (!page.measured) return
        const a = Math.ceil(page.room.min / 1e9), b = Math.floor(page.room.max / 1e9)
        keepGB = Math.max(a, Math.min(b, Math.round((a + b) / 2)))
    }
    onMeasuredChanged: firstKeep()
    Component.onCompleted: firstKeep()

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        Column {
            width: parent.width
            spacing: 14

            StepHeader {
                width: parent.width
                eyebrow: qsTr("REPAIR · YOUR FILES")
                eyebrowInk: page.h.ink
                title: qsTr("Make Your files smaller")
                sub: page.disk ? qsTr("For a place for files of its own beside it, on %1. Nothing else on the disk moves.").arg(page.disk.model)
                               : qsTr("No Zirah was found on this computer’s disks.")
            }

            // The disk now and after
            Tile {
                big: true
                width: parent.width
                height: bars.implicitHeight + 32
                Column {
                    id: bars
                    x: 18; y: 16
                    width: parent.width - 36
                    spacing: 8
                    Text { text: page.done ? qsTr("Before") : qsTr("Now"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    DiskBar {
                        width: parent.width; height: 34
                        parts: [{ f: 1, color: Look.dsk.zirah, label: qsTr("Your files · %1").arg(Setup.gb(page.measured ? page.room.size : page.fx.dataBytes || 0)) }]
                    }
                    Text { text: qsTr("After"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; topPadding: 4 }
                    DiskBar {
                        width: parent.width; height: 34
                        readonly property real size: page.measured ? page.room.size : (page.fx.dataBytes || 1)
                        readonly property real keep: page.measured ? page.keepGB * 1e9 : size * 0.7
                        parts: [{ f: keep / size, color: Look.dsk.zirah, label: qsTr("Your files · %1").arg(page.measured ? Setup.gb(keep) : "…") },
                                { f: Math.max(0.02, 1 - keep / size), color: Look.dsk.gold, label: page.measured ? "+ " + Setup.gb(size - keep) : qsTr("A new place") }]
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.measured ? qsTr("Your files holds %1 and keeps room to breathe; “%2” gets %3.").arg(Setup.gb(page.room.used))
                                                      .arg(page.placeName.trim() || qsTr("The new place")).arg(Setup.gb(page.room.size - page.keepGB * 1e9))
                                            : qsTr("The key opens Your files, read-only, to see how small it may become.")
                        color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // 1. The key   2. The size and the new place
            Row {
                id: two
                visible: !page.running && !page.done
                width: parent.width
                spacing: 12
                Tile {
                    width: (two.width - 12) / 2
                    height: Math.max(keyCol.implicitHeight, placeCol.implicitHeight) + 28
                    Column {
                        id: keyCol
                        x: 16; y: 14
                        width: parent.width - 32
                        spacing: 9
                        Row {
                            spacing: 9
                            Rectangle {
                                width: 20; height: 20; radius: Look.square ? 0 : 10
                                color: page.measured ? Look.tone.ok.fill : page.k.accFill
                                Text { visible: !page.measured; anchors.centerIn: parent; text: "1"; color: Look.mono ? Look.paper : "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                                PathIcon { visible: page.measured; anchors.centerIn: parent; size: 11; lineWidth: 3; path: "M5 12.5l4.5 4.5L19 7.5"; color: Look.mono ? Look.paper : "#FFFFFF" }
                            }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("The key"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.2
                            text: page.fx.encrypted === false ? qsTr("This disk’s files aren’t encrypted, so no key is needed.")
                                                              : qsTr("Your recovery key, from Welcome: 8 groups of 8 letters. Or the start-up password, on a computer without a security chip.")
                            color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        Field {
                            visible: page.fx.encrypted !== false
                            width: parent.width; height: 36
                            mono: true
                            placeholder: qsTr("cbdefghi-jklnrtuv-…")
                            name: qsTr("Recovery key or start-up password")
                            warn: page.wrongKey
                            text: page.key
                            input.echoMode: page.showKey ? TextInput.Normal : TextInput.Password
                            input.passwordCharacter: "•"
                            input.inputMethodHints: Qt.ImhHiddenText | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                            onEdited: { page.key = text; if (page.measured) Setup.reset() }
                            onAccepted: if (!page.measured && page.key !== "") page.look()
                        }
                        Row {
                            visible: page.fx.encrypted !== false
                            spacing: 8
                            Rectangle {
                                width: 16; height: 16; y: 1
                                radius: Look.square ? 0 : 3
                                color: page.showKey ? page.k.accFill : "transparent"
                                border.width: 1.5; border.color: page.showKey ? page.k.accFill : page.k.ringOff
                                PathIcon { visible: page.showKey; anchors.centerIn: parent; size: 11; lineWidth: 3; path: "M5 12.5l4.5 4.5L19 7.5"; color: Look.mono ? Look.paper : "#FFFFFF" }
                                MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: page.showKey = !page.showKey }
                            }
                            Text { text: qsTr("Show what I type"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            visible: text !== ""
                            text: page.wrongKey ? Setup.error : page.measuring ? Setup.message : ""
                            color: page.wrongKey ? Look.tone.bad.ink : page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                    }
                }
                Tile {
                    width: (two.width - 12) / 2
                    height: Math.max(keyCol.implicitHeight, placeCol.implicitHeight) + 28
                    opacity: page.measured ? 1 : 0.55
                    Column {
                        id: placeCol
                        x: 16; y: 14
                        width: parent.width - 32
                        spacing: 9
                        Row {
                            spacing: 9
                            Rectangle {
                                width: 20; height: 20; radius: Look.square ? 0 : 10
                                color: page.measured ? page.k.accFill : page.k.ringOff
                                Text { anchors.centerIn: parent; text: "2"; color: Look.mono ? Look.paper : "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                            }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("How small, and the new place"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        }
                        Item {
                            width: parent.width; height: 22
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Your files keeps"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                            Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: page.measured ? Setup.gb(page.keepGB * 1e9) : "…"; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        }
                        ValueSlider {
                            width: parent.width
                            enabled: page.canShrink
                            from: page.lo; to: Math.max(page.lo + 1, page.hi); step: 1
                            value: page.keepGB
                            name: qsTr("Your files keeps")
                            onMoved: (v) => page.keepGB = Math.round(v)
                        }
                        Text {
                            visible: page.measured && !page.canShrink
                            width: parent.width; wrapMode: Text.Wrap
                            text: qsTr("Your files is too full to give 1 GB: it needs %1.").arg(Setup.gb(page.room.min || 0))
                            color: Look.tone.bad.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        Row {
                            spacing: 16
                            Repeater {
                                model: [["zirah", qsTr("Zirah only, encrypted")], ["shared", qsTr("Shared (exFAT)")]]
                                delegate: Item {
                                    id: opt
                                    required property var modelData
                                    width: optRow.implicitWidth; height: optRow.implicitHeight
                                    Row {
                                        id: optRow
                                        spacing: 7
                                        Radio { y: 1; on: page.kind === opt.modelData[0] }
                                        Text { text: opt.modelData[1]; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                                    }
                                    MouseArea { anchors.fill: parent; enabled: page.measured; cursorShape: Qt.PointingHandCursor; onClicked: page.kind = opt.modelData[0] }
                                }
                            }
                        }
                        Field {
                            width: parent.width; height: 34
                            name: qsTr("The new place’s name")
                            text: page.placeName
                            warn: page.nameTaken
                            onEdited: page.placeName = text
                            Component.onCompleted: input.maximumLength = 40
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: page.nameTaken ? qsTr("There’s already a place called “%1”.").arg(page.placeName.trim())
                                                 : qsTr("Zirah makes it at its next start, and it shows up in Files.")
                            color: page.nameTaken ? Look.tone.bad.ink : page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }

            // Working, or done
            Deep {
                id: card
                visible: page.running || page.done
                width: parent.width
                height: 150
                hue: page.done ? Look.doneHue : Look.installHue
                rings: [{ right: -60, top: -90, size: 240, width: 24 }]
                Column {
                    x: 24; y: 22
                    width: parent.width - 48
                    spacing: 10
                    Text {
                        text: page.done ? qsTr("DONE IN %1 MIN %2 S").arg(Math.floor(Setup.elapsed / 60)).arg(Setup.elapsed % 60)
                             : Setup.stage === "unlock" ? qsTr("OPENING YOUR FILES") : Setup.stage === "check" ? qsTr("CHECKING")
                             : Setup.stage === "shrink" ? qsTr("MAKING IT SMALLER") : qsTr("THE PARTITIONS")
                        color: card.d.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: page.done ? qsTr("Your files is %1 now").arg(Setup.gb(page.shrunk.size || 0)) : Setup.message
                        color: card.d.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                    }
                    Rectangle {
                        width: parent.width; height: 8
                        radius: Look.square ? 0 : 4
                        color: card.d.track
                        Rectangle { width: parent.width * Math.max(0.01, (page.done ? 100 : Setup.pct) / 100); height: parent.height; radius: parent.radius; color: card.d.fill }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.done ? qsTr("Restart into Zirah: it makes “%1” (%2) before you log in, and it shows up in Files.").arg(page.shrunk.name || "").arg(Setup.gb(page.shrunk.freed || 0))
                                        : qsTr("Keep the computer on power. Moving files from the end of Your files can take a while.")
                        color: card.d.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            Tile {
                visible: page.failed
                big: true
                width: parent.width
                height: failText.implicitHeight + 28
                color: Look.tone.bad.soft
                edge: Look.tone.bad.line
                PathIcon { x: 14; y: 14; size: 18; lineWidth: 2.2; path: "M12 3l9.5 17h-19z M12 10v4.5 M12 17.5h.01"; color: Look.tone.bad.ink }
                Text {
                    id: failText
                    x: 44; y: 14
                    width: parent.width - 60
                    wrapMode: Text.Wrap
                    text: Setup.error
                    color: Look.tone.bad.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
            }
        }
    }

    function look() {
        if (!page.disk) return
        Setup.filesRoom(page.disk.path, page.key)
    }
    function start() {
        if (!page.disk || !page.canShrink) return
        const secret = page.key
        page.key = ""
        page.showKey = false
        Setup.shrinkFiles(page.disk.path, page.keepGB * 1e9, page.kind, page.placeName, secret)
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        text: page.done ? qsTr("Nothing else on %1 changed.").arg(page.disk ? page.disk.model : "")
              : page.running ? qsTr("It can’t stop halfway: keep the computer on until it’s done.")
              : qsTr("Back up first: Zirah Backup, or Copy your files.")
        Btn {
            text: qsTr("Back")
            enabled: !Setup.running
            onClicked: { page.key = ""; Setup.reset(); page.host.step = "repair" }
        }
        Btn {
            visible: !page.measured && !page.done
            text: page.measuring ? qsTr("Looking…") : qsTr("Look")
            kind: "primary"
            pad: 20
            enabled: !!page.disk && !Setup.running && (page.fx.encrypted === false || page.key !== "")
            onClicked: page.look()
        }
        Btn {
            visible: page.measured && !page.done
            text: qsTr("Make it smaller")
            kind: "primary"
            pad: 20
            enabled: page.canShrink && !page.nameTaken && page.placeName.trim() !== "" && !Setup.running && (page.fx.encrypted === false || page.key !== "")
            onClicked: page.start()
        }
        Btn {
            visible: page.done
            text: qsTr("Restart")
            kind: "primary"
            pad: 20
            onClicked: Setup.restart()
        }
    }
}
