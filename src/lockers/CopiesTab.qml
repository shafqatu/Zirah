import QtQuick
import Zirah.Ui
import Zirah.Lockers

// A locker's Copies tab (boxes, containers, projects, VMs): its copies on a
// line through time, what each holds, the one picked (Look inside, Put
// back…), how a container is copied, and its place in the job. copies.h.
Column {
    id: tab
    property string name: ""
    property string kind: "box"          // box, container, project, vm
    readonly property var info: Copies.lockers ? Copies.locker(name) : ({})
    readonly property var copies: (info.copies || []).filter(c => c.complete)   // newest first
    readonly property var job: Copies.job
    readonly property var prog: Copies.progress
    readonly property bool going: Copies.busy && prog.name === name
    readonly property color hue: "#0F766E"
    property string pickedId: ""
    readonly property var picked: copies.find(c => c.id === pickedId) || copies[0] || null
    property var manifest: ({})
    readonly property var settings: Copies.lockers ? Copies.settingsFor(name) : ({})
    spacing: 12

    onPickedChanged: { win.pickedCopy = picked; if (picked && manifest.copy !== picked.id) Copies.lookInside(name, picked.id) }
    Component.onDestruction: if (win.pickedCopy === picked) win.pickedCopy = null
    Component.onCompleted: { Copies.refresh(); if (picked) Copies.lookInside(name, picked.id) }
    Connections {
        target: Copies
        function onManifestReady(n, c, m) { if (n === tab.name) tab.manifest = m }
    }

    function partHue(key) { return ({ home: "#3B82F6", system: "#8B5CF6", data: "#F59E0B", image: "#64748B", disk: "#0E7490", files: "#16A34A" })[key] || "#94A3B8" }
    function partWords(p) {
        const k = p.part
        if (k === "home") return [qsTr("Home folder"), qsTr("Linux files › %1: your files in the box").arg(tab.name)]
        if (k === "system") return tab.kind === "box" ? [qsTr("Software inside"), qsTr("The box’s own system, with all you installed in it")]
                                                      : [qsTr("Changes inside it"), qsTr("What changed outside its saved data")]
        if (k === "data") { const v = ((p.paths || [])[0] || "").replace(/^.*\.data-/, "").replace(/\.tar$/, ""); return [qsTr("Saved data: %1").arg(v), qsTr("Its own files, read while it was paused")] }
        if (k === "image") return [qsTr("Its image"), qsTr("Built on this computer, so it’s kept too")]
        if (k === "disk") return [qsTr("Disk"), qsTr("From a still picture, while it ran")]
        if (k === "files") return tab.kind !== "vm" ? [qsTr("Its folder"), qsTr("The compose file and what’s beside it")]
                                 : tab.held.some(h => h.part === "disk") ? [qsTr("Its folder"), qsTr("Its security chip and firmware settings")]
                                 : [qsTr("Its folder"), qsTr("Its disk, security chip and firmware settings")]
        return [qsTr("Settings"), tab.kind === "box" ? qsTr("Folders it sees, devices, X11, its apps in search and the dock")
                                  : tab.kind === "vm" ? qsTr("Its memory, cores, screen and shared folders")
                                  : tab.kind === "project" ? qsTr("Its containers and how each was made")
                                  : qsTr("How it was made: image, ports, variables, folders")]
    }
    readonly property var held: picked ? picked.parts.map(p => ({ part: p.part, paths: p.paths, bytes: p.bytes })) : []
    readonly property real heldTotal: held.reduce((a, p) => a + p.bytes, 0)

    // ---- Being copied now
    Rectangle {
        visible: tab.going
        width: parent.width; height: goCol.implicitHeight + 28
        radius: Look.heroR
        readonly property var deep: Look.deepOf(tab.hue)
        id: goCard
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: goCard.deep.a }
            GradientStop { position: 1; color: goCard.deep.b }
        }
        Column {
            id: goCol
            x: 18; y: 14; width: parent.width - 36 - 110
            spacing: 8
            Text {
                text: tab.prog.what === "restore" ? qsTr("Putting back a copy of %1").arg(tab.name) : qsTr("Backing up %1").arg(tab.name)
                color: goCard.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold
            }
            Text { text: tab.prog.stage || ""; color: goCard.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Rectangle {
                width: parent.width; height: 6; radius: 3
                color: Qt.rgba(1, 1, 1, 0.22)
                Rectangle { height: 6; radius: 3; color: "#FFFFFF"; width: parent.width * (tab.prog.partTotal > 0 ? Math.min(1, tab.prog.partRead / tab.prog.partTotal) : 0.06) }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: (tab.prog.partTotal > 0 ? qsTr("%1 of %2 read").arg(Machines.niceSize(tab.prog.partRead)).arg(Machines.niceSize(tab.prog.partTotal)) + " · " : "")
                      + (tab.prog.what === "restore" ? qsTr("Fetched from the backup and checked as it comes.")
                         : tab.kind === "box" ? qsTr("It keeps running while it’s read. If apt or dnf were installing, Lockers would wait for it to finish first.")
                         : tab.kind === "vm" ? qsTr("It keeps running: QEMU holds a still picture of its disk, and the copy is read from that.")
                         : qsTr("Read straight into the backup: no second copy on this computer’s disk."))
                color: goCard.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        PushButton { anchors.right: parent.right; anchors.rightMargin: 18; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Stop"); readonly property string command: "stopBackup"; onClicked: win.run(command) }
    }

    // ---- The copies through time
    Rectangle {
        width: parent.width; height: 126
        radius: Look.ir + 2
        color: Look.card
        border.width: 1; border.color: Look.cardBorder
        Text {
            x: 14; y: 11
            text: tab.copies.length ? (tab.copies.length === 1 ? qsTr("1 copy of %1").arg(tab.name) : qsTr("%1 copies of %2").arg(tab.copies.length).arg(tab.name)) : qsTr("No copies of %1 yet").arg(tab.name)
            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
        Text {
            anchors.right: parent.right; anchors.rightMargin: 14; y: 12
            text: qsTr("Every night for a month, then one a week, while there’s room")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Item {
            id: line
            x: 24; width: parent.width - 48
            y: 40; height: 74
            // Oldest on the left; the newest month spread over the right three quarters
            readonly property var dots: {
                const list = tab.copies.slice().reverse()
                const recent = list.filter(c => Date.now() - c.time < 31 * 86400000), older = list.filter(c => Date.now() - c.time >= 31 * 86400000)
                const out = []
                older.forEach((c, i) => out.push({ c: c, x: older.length > 1 ? 0.02 + 0.2 * i / (older.length - 1) : 0.1, weekly: true }))
                recent.forEach((c, i) => out.push({ c: c, x: recent.length > 1 ? 0.28 + 0.62 * i / (recent.length - 1) : 0.88, weekly: false }))
                return out
            }
            Rectangle { y: 22; width: parent.width; height: 3; radius: 1.5; color: Look.track }
            Repeater {
                model: line.dots
                delegate: Rectangle {
                    id: dot
                    required property var modelData
                    readonly property bool on: tab.picked && tab.picked.id === modelData.c.id
                    x: line.width * modelData.x - width / 2
                    y: 23.5 - height / 2
                    width: on ? 16 : (modelData.weekly ? 11 : 9); height: width; radius: Look.square ? 0 : width / 2
                    color: on ? Look.accentFill : (modelData.weekly ? (Look.mono ? Look.paper : (Look.dark ? "#71717A" : "#94A3B8")) : (Look.mono ? Look.ink : Look.heroOf(tab.hue).mid))
                    border.width: Look.mono && modelData.weekly ? 1.5 : (on ? 3 : 0)
                    border.color: on ? (Look.dark ? "#1E1E21" : "#FFFFFF") : Look.ink
                    MouseArea { id: dotMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: tab.pickedId = dot.modelData.c.id }
                    // (a copy: when it was made)
                    HoverTip { target: dot; hovered: dotMouse.containsMouse; text: dot.Accessible.name }
                    Accessible.role: Accessible.Button
                    Accessible.name: Copies.whenWords(modelData.c.time)
                }
            }
            // Now: the locker as it is
            Rectangle {
                visible: tab.info.here !== false
                x: line.width * 0.97 - 7; y: 16.5; width: 14; height: 14; radius: Look.square ? 0 : 7
                color: Look.paper; border.width: 2.5; border.color: Look.mono ? Look.ink : Look.tone("ok").fill
            }
            Column {
                visible: !!tab.picked
                x: Math.max(0, Math.min(line.width - width, line.width * (line.dots.find(d => tab.picked && d.c.id === tab.picked.id) || { x: 0.9 }).x - width / 2))
                y: 38
                Text { anchors.horizontalCenter: parent.horizontalCenter; text: tab.picked ? Copies.whenWords(tab.picked.time) : ""; color: Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold }
                Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("picked"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
            }
            Text {
                visible: tab.copies.length > 1 && line.dots.length > 0 && line.dots[0].c.id !== (tab.picked || {}).id
                x: Math.max(0, line.width * line.dots[0].x - 10); y: 38
                text: tab.copies.length > 1 ? Copies.dayWords(line.dots[0].c.time) + "\n" + qsTr("the first") : ""
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
            }
        }
    }

    // ---- What each copy holds · the copy picked
    Row {
        width: parent.width
        spacing: 12
        visible: !!tab.picked
        Rectangle {
            id: holdCard
            width: (parent.width - 12) * 0.55; height: Math.max(holdCol.implicitHeight, pickCol.implicitHeight) + 26
            radius: Look.ir + 2
            color: Look.card
            border.width: 1; border.color: Look.cardBorder
            Column {
                id: holdCol
                x: 14; y: 13; width: parent.width - 28
                spacing: 8
                Item {
                    width: parent.width; height: 18
                    Text { text: qsTr("What this copy holds"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { anchors.right: parent.right; text: qsTr("%1 in all").arg(Machines.niceSize(tab.heldTotal)); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
                Rectangle {
                    width: parent.width; height: 10; radius: 5; color: Look.track; clip: true
                    Row {
                        Repeater {
                            model: tab.held
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                width: tab.heldTotal > 0 ? holdCol.width * modelData.bytes / tab.heldTotal : 0; height: 10
                                color: Look.mono ? (index % 2 ? Look.rgba(Look.ink, 0.35) : Look.ink) : tab.partHue(modelData.part)
                            }
                        }
                    }
                }
                Repeater {
                    model: tab.held
                    delegate: Item {
                        required property var modelData
                        required property int index
                        width: holdCol.width; height: 40
                        Rectangle { width: parent.width; height: 1; color: Look.line }
                        Rectangle { x: 0; y: 13; width: 10; height: 10; radius: Look.square ? 0 : 3; color: Look.mono ? (index % 2 ? Look.rgba(Look.ink, 0.35) : Look.ink) : tab.partHue(modelData.part) }
                        Column {
                            x: 18; y: 6; width: parent.width - 18 - 70
                            Text { width: parent.width; elide: Text.ElideRight; text: tab.partWords(modelData)[0]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; elide: Text.ElideRight; text: tab.partWords(modelData)[1]; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                        }
                        Text { anchors.right: parent.right; y: 8; text: Machines.niceSize(modelData.bytes); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    }
                }
            }
        }
        Rectangle {
            id: pickCard
            width: (parent.width - 12) * 0.45; height: holdCard.height
            radius: Look.ir + 2
            readonly property var hero: Look.heroOf(tab.hue)
            gradient: Gradient {
                GradientStop { position: 0; color: pickCard.hero.a }
                GradientStop { position: 1; color: pickCard.hero.b }
            }
            border.width: 1; border.color: pickCard.hero.border
            Column {
                id: pickCol
                x: 14; y: 13; width: parent.width - 28
                spacing: 6
                Text { text: (tab.info.here === false ? qsTr("The last copy") : qsTr("The copy you picked")).toUpperCase(); color: pickCard.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                Text { text: tab.picked ? Copies.whenWords(tab.picked.time) : ""; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold }
                Repeater {
                    model: {
                        const m = tab.manifest, out = []
                        if (!tab.picked) return out
                        if (m.copy === tab.picked.id) {
                            if (m.kind === "vm") out.push(m.running ? (m.helper === "clean" ? qsTr("While it ran; the system inside finished writing first") : qsTr("While it ran, like after a power cut (no helper inside)")) : qsTr("While it was stopped"))
                            else if (m.heldSeconds) out.push(qsTr("Paused for %1 s while its saved data was read").arg(m.heldSeconds))
                            else if (m.running) out.push(qsTr("While it ran"))
                        }
                        out.push(qsTr("%1 new · %2 in all").arg(Machines.niceSize(tab.picked.added)).arg(Machines.niceSize(tab.picked.bytes)))
                        out.push(Date.now() - tab.picked.time < 31 * 86400000 ? qsTr("Kept a month; longer if it’s the week’s one") : qsTr("The week’s copy: kept ten years, while there’s room"))
                        return out
                    }
                    delegate: Row {
                        required property var modelData
                        spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.ok; size: 12; lineWidth: 2.4; color: Look.tone("ok").ink }
                        Text { width: pickCol.width - 18; wrapMode: Text.Wrap; text: modelData; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
                Item { width: 1; height: 4 }
                Row {
                    spacing: 8
                    PushButton {
                        text: tab.info.here === false ? qsTr("Bring back…") : qsTr("Put back…"); primary: true
                        enabled: !Copies.busy && Copies.problem === ""
                        readonly property string command: "putBack"
                        onClicked: win.run(command)
                    }
                }
            }
        }
    }

    // ---- How a container (or project) is copied
    Rectangle {
        visible: tab.kind === "container"
        width: parent.width; height: howCol.implicitHeight + 26
        radius: Look.ir + 2
        color: Look.card
        border.width: 1; border.color: Look.cardBorder
        Column {
            id: howCol
            x: 14; y: 13; width: parent.width - 28
            spacing: 10
            Text { text: qsTr("While its saved data is read"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Row {
                width: parent.width
                spacing: 10
                Repeater {
                    model: [["pause", qsTr("Pause it"), qsTr("For a few seconds, then it carries on where it was. Best for databases.")],
                            ["running", qsTr("Keep it running"), qsTr("Fine for files that don’t change. A database may be caught mid-write.")],
                            ["stop", qsTr("Stop, then start it"), qsTr("The cleanest copy, but it’s away for the whole copy.")]]
                    delegate: Rectangle {
                        id: way
                        required property var modelData
                        readonly property bool on: tab.settings.how === modelData[0]
                        width: (howCol.width - 20) / 3; height: wayCol.implicitHeight + 20
                        radius: Look.ir
                        color: on ? Look.accentSoft : Look.cardSolid
                        border.width: on ? 2 : 1; border.color: on ? Look.accent : Look.cardBorder
                        Column {
                            id: wayCol
                            x: 12; y: 10; width: parent.width - 24
                            spacing: 3
                            Text { text: way.modelData[1]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: way.modelData[2]; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Copies.setSetting(tab.name, "how", way.modelData[0]) }
                    }
                }
            }
            Repeater {
                model: [["image", qsTr("Its image too"), qsTr("Images from a registry come again by their exact version; one built here is always kept")],
                        ["changes", qsTr("Changes inside it, outside saved data"), qsTr("Usually logs and caches: an update would drop them too")]]
                delegate: Item {
                    required property var modelData
                    width: howCol.width; height: 40
                    Rectangle { width: parent.width; height: 1; color: Look.line }
                    Column {
                        y: 6; width: parent.width - 60
                        Text { text: modelData[1]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: modelData[2]; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    Toggle {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        checked: !!tab.settings[modelData[0]]
                        name: modelData[1]
                        onToggled: on => Copies.setSetting(tab.name, modelData[0], on)
                    }
                }
            }
        }
    }

    // ---- A VM: what goes with it
    Rectangle {
        visible: tab.kind === "vm"
        width: parent.width; height: vmCol.implicitHeight + 26
        radius: Look.ir + 2
        color: Look.card
        border.width: 1; border.color: Look.cardBorder
        Column {
            id: vmCol
            x: 14; y: 13; width: parent.width - 28
            spacing: 0
            Repeater {
                model: [[Look.icons.vm, qsTr("Disk"), qsTr("Read whole each night while it runs, from a still picture; stored as changes")],
                        [Look.icons.chip, qsTr("Security chip"), qsTr("Goes with it, so BitLocker and Windows Hello still work after putting back")],
                        [Look.icons.shield, qsTr("Firmware settings"), qsTr("Boot order and Secure Boot keys")],
                        ["M3 7h4l2-3h6l2 3h4v12H3z M12 10a3 3 0 1 0 0 6a3 3 0 1 0 0-6z", qsTr("Snapshots"), qsTr("Stay inside it. A copy made while it runs holds it as it is now")],
                        [Look.icons.x, qsTr("Memory"), qsTr("Not kept: putting back starts it fresh, like after a restart")]]
                delegate: Item {
                    required property var modelData
                    required property int index
                    width: vmCol.width; height: 38
                    Rectangle { visible: index > 0; width: parent.width; height: 1; color: Look.line }
                    PathIcon { y: 11; path: modelData[0]; size: 16; lineWidth: 2; color: index === 4 ? Theme.c.muted : (Look.mono ? Look.ink : Look.heroOf("#0E7490").ink) }
                    Text { x: 26; y: 10; width: 140; text: modelData[1]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { x: 170; y: 11; width: parent.width - 170; elide: Text.ElideRight; text: modelData[2]; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            Rectangle {
                visible: tab.manifest.kind === "vm" && tab.manifest.running === true
                width: parent.width; height: helperText.implicitHeight + 18
                radius: Look.ir
                readonly property bool clean: tab.manifest.helper === "clean"
                color: Look.tone(clean ? "ok" : "warn").soft
                Text {
                    id: helperText
                    x: 12; y: 9; width: parent.width - 24; wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    text: parent.clean ? qsTr("<b>The system inside helps make it clean.</b> QEMU’s helper has it finish writing before the still picture.")
                                       : qsTr("<b>%1 has no helper inside.</b> Its copy is like after a power cut, which most systems recover from. Add qemu-guest-agent in it (on Windows: from the drivers disc) for clean copies.").arg(tab.name)
                    color: Look.tone(parent.clean ? "ok" : "warn").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
    }

    // ---- The job
    Rectangle {
        width: parent.width; height: 56
        radius: Look.ir + 2
        color: Look.card
        border.width: 1; border.color: Look.cardBorder
        PathIcon { x: 16; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.clock; size: 20; lineWidth: 2; color: Look.mono ? Look.ink : Look.heroOf(tab.hue).ink }
        Column {
            x: 48; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 48 - jobButtons.width - 24
            Text {
                width: parent.width; elide: Text.ElideRight
                text: tab.info.inJob ? qsTr("In the job “%1”").arg(tab.job.name) : qsTr("Not in a job")
                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; elide: Text.ElideRight
                text: tab.info.inJob ? ((tab.job.when ? tab.job.when + " · " : "") + (tab.job.next ? qsTr("next: %1").arg(Copies.whenWords(tab.job.next)) : ""))
                                     : qsTr("Add it to Zirah Jobs’ “Back up lockers” job to keep it every night")
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Row {
            id: jobButtons
            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton { text: tab.info.inJob ? qsTr("Open in Jobs") : qsTr("Add to the job"); readonly property string command: tab.info.inJob ? "scheduleBackup" : "addToJob"; onClicked: win.run(command) }
            PushButton { text: qsTr("Back up now"); enabled: !Copies.busy && Copies.problem === ""; readonly property string command: "backUpNow"; onClicked: win.run(command) }
        }
    }
}
