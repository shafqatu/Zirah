import QtQuick
import Zirah.Ui
import Zirah.Clouds
import "CloudParts.js" as P

// The details pane's part for a file or folder in a cloud drive (the board's
// right-hand panel): where it is (kept, here for now, online only, going
// up), "Keep on this computer" for a folder with the room it takes, the
// "Changed in two places" choice (Keep both first), and Share a link… /
// Open on the web.
Column {
    id: card
    required property var host
    property string path: ""
    property bool isDir: false
    property real size: 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property var drive: { Clouds.state; return Clouds.driveFor(path) }
    readonly property bool topOfDrive: drive.mount === path
    readonly property var kept: { Clouds.state; return Clouds.keptFor(path) }
    readonly property bool keptHere: kept.path !== undefined && (drive.mount + "/" + kept.path) === path
    readonly property var conflict: { Clouds.state; return Clouds.conflictFor(path) }
    readonly property var upload: { Clouds.state; return Clouds.uploadFor(path) }
    readonly property string where: { Clouds.state; return Clouds.stateOf(path, size, isDir) }
    visible: drive.id !== undefined
    spacing: 10

    // What keeping this folder would take (asked when the folder is shown)
    property var room: ({})
    property string roomFor: ""
    onPathChanged: room = ({})
    function askRoom() {
        if (!isDir || topOfDrive || kept.path !== undefined || roomFor === path) return
        roomFor = path
        const p = path
        Clouds.ask("keepInfo", { path: p }, (r) => { if (card.path === p) card.room = r })
    }
    Timer { interval: 400; running: card.visible && card.isDir && !card.topOfDrive && card.kept.path === undefined; onTriggered: card.askRoom() }

    component Box: Rectangle {
        default property alias content: inner.data
        property string tone: ""   // "" | warn | ok
        width: card.width
        height: inner.implicitHeight + 24
        radius: card.c.radius
        readonly property color hue: tone === "warn" ? card.c.warn : tone === "ok" ? card.c.ok : card.c.accent
        color: card.mono ? card.c.bg : tone === "" ? card.c.card : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, card.t.dark ? 0.14 : 0.08)
        border.width: card.mono && tone === "warn" ? 2 : 1
        border.color: card.mono ? card.c.text : tone === "" ? card.c.cardBorder : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, 0.4)
        Column { id: inner; x: 12; y: 12; width: parent.width - 24; spacing: 8 }
    }
    component Words: Text {
        width: parent ? parent.width : 0
        wrapMode: Text.Wrap
        color: card.t.sideMuted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
    }
    component Title: Text {
        width: parent ? parent.width : 0
        wrapMode: Text.Wrap
        color: card.t.sideText; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
    }
    component Bar: Rectangle {
        property real part: 0
        property color ink: card.c.accent
        height: 6; radius: card.c.square ? 0 : 3
        color: card.mono ? "transparent" : (card.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1))
        border.width: card.mono ? 1 : 0; border.color: card.c.text
        Rectangle { width: Math.max(parent.height, parent.width * Math.min(1, parent.part)); height: parent.height; radius: parent.radius; color: card.mono ? card.c.text : parent.ink }
    }

    // ---- Changed in two places ----
    Box {
        visible: card.conflict.path !== undefined
        tone: "warn"
        Row {
            spacing: 6
            PathIcon { size: 15; lineWidth: 2.2; path: P.icon.warn; color: card.mono ? card.c.text : card.c.warn }
            Title { width: card.width - 50; text: qsTr("Changed in two places") }
        }
        Words { text: qsTr("It was changed here and at %1 before either saw the other. Nothing was overwritten: both are kept until you choose.").arg(card.drive.label || "") }
        Repeater {
            model: [
                { who: qsTr("This computer"), when: card.conflict.mineTime, size: card.conflict.mineSize, d: P.icon.computer },
                { who: card.drive.label || "", when: card.conflict.theirsTime, size: card.conflict.theirsSize, d: P.icon.cloud }
            ]
            delegate: Rectangle {
                required property var modelData
                width: parent.width; height: 40
                radius: card.c.itemRadius
                color: card.mono ? card.c.bg : card.c.card
                border.width: 1; border.color: card.mono ? card.c.text : card.c.cardBorder
                PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2; path: modelData.d; color: card.c.text }
                Column {
                    x: 34; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 44; spacing: 1
                    Text { text: modelData.who; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text {
                        text: (modelData.when ? Say.date(new Date(modelData.when * 1000), "d MMM HH:mm") : "") + " · " + P.size(modelData.size)
                        color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
        }
        PushButton {
            width: parent.width; primary: true; fontSize: 12.5
            text: qsTr("Keep both")
            onClicked: card.resolve("both")
        }
        PushButton { width: parent.width; fontSize: 12; text: qsTr("Use mine"); onClicked: card.resolve("mine") }
        PushButton { width: parent.width; fontSize: 12; text: qsTr("Use %1’s").arg(card.drive.label || qsTr("the service")); onClicked: card.resolve("theirs") }
        Words { text: qsTr("Keep both gives yours a name of its own, “… (your copy)”, and the other keeps the file’s name.") }
    }

    // ---- Keep on this computer (a folder) ----
    Box {
        visible: card.isDir && !card.topOfDrive
        tone: card.kept.path !== undefined ? (card.kept.state === "error" ? "warn" : "ok") : ""
        Item {
            width: parent.width; height: Math.max(keepTitle.implicitHeight, keepToggle.height)
            Title { id: keepTitle; width: parent.width - keepToggle.width - 8; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Keep on this computer") }
            Toggle {
                id: keepToggle
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                checked: card.kept.path !== undefined
                enabled: card.kept.path === undefined || card.keptHere
                onToggled: (on) => on ? card.host.keepFolder(card.path, card.room) : card.host.stopKeeping(card.path)
            }
        }
        Words {
            text: {
                const k = card.kept
                if (k.path !== undefined && !card.keptHere) return qsTr("Kept with “%1”: everything in it is on this computer.").arg(k.path.split("/").pop())
                if (k.state === "fetching") return k.total > 0 ? qsTr("Fetching every file: %1 of %2. You can keep working; what’s here already opens.").arg(P.size(k.done)).arg(P.size(k.total))
                                                               : qsTr("Fetching every file in it. You can keep working; what’s here already opens.")
                if (k.state === "error") return k.problem
                if (k.path !== undefined) return qsTr("All %1 files are on this computer and open without the internet. Changes go both ways every few minutes.").arg(k.files || 0)
                if (card.room.bytes !== undefined) return qsTr("Every file comes down (%1, %2 files) and changes go both ways. Files opened before stay here a while anyway.").arg(P.size(card.room.bytes)).arg(card.room.files)
                return qsTr("Every file comes down and changes go both ways, so it all opens without the internet.")
            }
        }
        Bar { visible: card.kept.state === "fetching" && card.kept.total > 0; width: parent.width; part: card.kept.total > 0 ? card.kept.done / card.kept.total : 0 }
        // The room it takes on this computer
        Column {
            visible: card.kept.path === undefined && card.room.bytes !== undefined
            width: parent.width; spacing: 4
            Item {
                width: parent.width; height: roomText.implicitHeight
                Text { id: roomText; text: qsTr("Room on this computer"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                Text { anchors.right: parent.right; text: qsTr("%1 free").arg(P.size(card.room.free)); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11) }
            }
            Bar { width: parent.width; part: card.room.free > 0 ? card.room.bytes / card.room.free : 1; ink: card.room.bytes > card.room.free ? (card.t.danger || "#DC2626") : card.c.accent }
            Words { text: card.room.bytes > card.room.free ? qsTr("That’s more than this computer has free.") : qsTr("%1 free after keeping it.").arg(P.size(card.room.free - card.room.bytes)) }
        }
        PushButton {
            visible: card.kept.state === "error" && card.keptHere
            width: parent.width; fontSize: 12
            text: qsTr("Go ahead and sync")
            onClicked: Clouds.ask("syncFolder", { path: card.path, force: true }, (r) => { if (r.error) card.host.toast(r.error) })
        }
    }

    // ---- A file: where it is ----
    Box {
        visible: !card.isDir && card.conflict.path === undefined
        Row {
            spacing: 8
            CloudBadge { state_: card.where; size: 18; anchors.verticalCenter: parent.verticalCenter }
            Title {
                width: card.width - 50
                anchors.verticalCenter: parent.verticalCenter
                text: card.where === "kept" ? qsTr("Kept on this computer") : card.where === "here" ? qsTr("Here for now")
                    : card.where === "uploading" ? qsTr("Going up") : card.where === "fetching" ? qsTr("Coming down") : card.where === "needs" ? qsTr("Needs you")
                    : qsTr("Online only")
            }
        }
        Words {
            text: card.where === "kept" ? qsTr("It’s in a kept folder: it opens without the internet, and changes go both ways.")
                : card.where === "here" ? qsTr("You opened it lately, so it’s here and opens at once. Files keeps opened files a while (up to %1 in all).").arg(qsTr("%1 GB").arg((Clouds.state.settings || {}).cacheGB || 10))
                : card.where === "uploading" ? (Clouds.paused ? qsTr("Waiting: uploads are paused.") : Clouds.metered ? qsTr("Waiting for a network that isn’t metered.")
                                                : qsTr("Your changes go up %1 after you stop.").arg(qsTr("5 seconds")))
                : card.where === "fetching" ? qsTr("Its folder is being kept on this computer; it’s on its way.")
                : Clouds.online ? qsTr("Only at %1. Opening it fetches it (and it stays a while).").arg(card.drive.label || "")
                                : qsTr("Only at %1, and there’s no internet now, so it can’t open.").arg(card.drive.label || "")
        }
        Bar {
            visible: card.upload.size !== undefined
            width: parent.width
            part: card.upload.uploading ? 0.5 : 0.08
        }
    }

    // ---- The service's own: links and its page ----
    Column {
        visible: !card.topOfDrive || card.isDir
        width: parent.width; spacing: 6
        PushButton {
            visible: card.drive.canShare === true
            width: parent.width
            fontSize: 12
            text: qsTr("Share a link…")
            onClicked: card.host.shareLink(card.path)
        }
        PushButton {
            width: parent.width
            fontSize: 12
            text: qsTr("Open on the web")
            onClicked: card.host.openOnWeb(card.path)
        }
    }

    function resolve(how) {
        Clouds.ask("resolve", { path: card.path, how: how }, (r) => {
            if (r.error) { card.host.toast(r.error); return }
            card.host.toast(how === "both" ? qsTr("Both are kept: yours has “your copy” in its name.")
                            : how === "mine" ? qsTr("Yours is the file now; it goes up shortly.")
                                             : qsTr("%1’s is the file now.").arg(card.drive.label || ""))
            card.host.folderModel.refresh()
        })
    }
}
