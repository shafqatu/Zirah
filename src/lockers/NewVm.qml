import QtQuick
import Ferrix.Ui
import Ferrix.Lockers

// A new virtual machine, as on the board: where it starts from (a disc
// image, Windows 11, Ferrix itself or a ready-made Linux), what Lockers read
// on the disc (which system, which chip), what it may use, a name and
// whether it goes online. QEMU isn't here yet: the add-on card comes first.
Item {
    id: page
    property string startSource: ""          // where it starts from, when opened from Disc images
    property string startDisc: ""
    property string source: "disc"          // disc, windows, ferrix, ready
    property string disc: ""                 // the chosen file
    property var facts: ({})                 // Lockers' reading of it
    property string ready: "debian-13"
    property int cores: 2
    property int memoryGB: 4
    property int diskGB: 40
    property string network: "online"
    property string name: ""
    property bool nameTouched: false
    property string password: ""
    readonly property bool windows: source === "windows"
    readonly property var readyChoice: Machines.readyMade.find(r => r.key === ready) || ({})
    readonly property string os: source === "ready" ? (readyChoice.os || "") : (facts.os || (windows ? qsTr("Windows 11") : ""))
    readonly property string kind: windows ? "windows" : source === "ferrix" ? "ferrix" : source === "ready" ? "linux" : (facts.kind || "linux")
    readonly property var spec: ({
        source: source, name: name.trim(), os: os, kind: kind, arch: facts.arch || "",
        disc: source === "disc" || windows ? disc : "", image: source === "ferrix" ? disc : "", ready: ready,
        cores: cores, memoryMB: memoryGB * 1024, diskGB: diskGB, network: network, startNow: true, password: password
    })
    readonly property string problem: Machines.problemWith(spec)
    readonly property var making: Machines.making
    readonly property bool busy: !!making.name && making.step !== "failed" && making.step !== "done"
    readonly property var vmHue: "#0E7490"

    function pick(s) {
        source = s
        disc = ""
        facts = ({})
        // What it asks for, leaving Ferrix at least 1.5 GB
        const most = Math.max(1, Math.floor(Machines.hostMemory / 1073741824 - 1.5))
        if (s === "windows") { cores = Math.min(4, Machines.hostCores); memoryGB = Math.min(8, most); diskGB = 64 }
        else { cores = Math.min(2, Machines.hostCores); memoryGB = Math.min(4, most); diskGB = s === "ferrix" ? 24 : 40 }
        rename()
        // The newest disc image that suits, picked for you
        const want = s === "windows" ? (d => d.kind === "windows") : s === "ferrix" ? (d => d.kind === "ferrix") : (d => d.kind !== "windows" && d.kind !== "ferrix" && !d.image)
        const first = Machines.discs.find(d => want(d) && d.fits)
        if (first && s !== "ready") choose(first.path)
    }
    function choose(path) {
        disc = path
        facts = path === "" ? ({}) : Machines.probe(path)
        rename()
    }
    function rename() { if (!nameTouched) name = Machines.suggestName(os, kind) }
    Component.onCompleted: {
        Machines.refreshDiscs()
        pick(startSource || "disc")
        if (startDisc !== "") choose(startDisc)
    }

    PageHeader {
        id: head
        x: 18; y: 14; width: parent.width - 36
        backButton: true
        onBack: win.go("vms")
        title: qsTr("New virtual machine")
        sub: qsTr("Where it starts from")
    }

    Flickable {
        id: flick
        anchors.top: head.bottom; anchors.topMargin: 12
        anchors.left: parent.left; anchors.right: parent.right
        anchors.bottom: bottomRow.top; anchors.bottomMargin: 10
        contentHeight: body.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: body
            x: 18
            width: flick.width - 36
            spacing: 12

            AddonCard { width: parent.width; visible: !Machines.qemu }

            // ---- where it starts from ----
            Grid {
                id: tiles
                width: parent.width
                columns: 4
                spacing: 8
                Repeater {
                    model: [
                        { key: "disc", title: qsTr("A disc image"), sub: qsTr(".iso: Linux, BSD, others"), icon: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 10a2 2 0 1 0 0 4a2 2 0 1 0 0-4z", hue: page.vmHue },
                        { key: "windows", title: qsTr("Windows 11"), sub: qsTr("with its chip and Secure Boot"), icon: "M3 4h18v12H3z M8 20h8 M12 16v4 M10 7.5h4v4h-4z", hue: "#2563EB" },
                        { key: "ferrix", title: qsTr("Ferrix"), sub: qsTr("try a version, safely"), icon: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7a5 5 0 1 0 0 10a5 5 0 1 0 0-10z M12 3v4 M12 17v4 M3 12h4 M17 12h4", hue: "#1D4ED8" },
                        { key: "ready", title: qsTr("Ready-made Linux"), sub: qsTr("Debian, Ubuntu: no installing"), icon: Look.icons.arrowIn, hue: "#16A34A" }
                    ]
                    delegate: Rectangle {
                        id: tile
                        required property var modelData
                        readonly property bool on: page.source === modelData.key
                        width: (tiles.width - 24) / 4; height: 64
                        radius: Look.ir
                        color: on ? Look.accentSoft : (tileMouse.containsMouse ? Theme.c.hover : Look.card)
                        border.width: on ? 2 : 1
                        border.color: on ? Look.accent : Look.cardBorder
                        Rectangle {
                            id: tileIcon
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            width: 34; height: 34; radius: Look.square ? 0 : 8
                            color: Look.mono ? Look.paper : Look.heroOf(tile.modelData.hue).soft
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            PathIcon { anchors.centerIn: parent; path: tile.modelData.icon; size: 18; lineWidth: 2; color: Look.mono ? Look.ink : Look.heroOf(tile.modelData.hue).mid }
                        }
                        Column {
                            anchors.left: tileIcon.right; anchors.leftMargin: 10; anchors.right: parent.right; anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            Text { width: parent.width; elide: Text.ElideRight; text: tile.modelData.title; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; elide: Text.ElideRight; text: tile.modelData.sub; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                        }
                        MouseArea { id: tileMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.pick(tile.modelData.key) }
                        Accessible.role: Accessible.RadioButton; Accessible.name: modelData.title; Accessible.checked: on
                    }
                }
            }

            // ---- Windows 11: what it asks for, and the disc ----
            Item {
                width: parent.width
                height: Math.max(winReq.implicitHeight, winDisc.height)
                visible: page.windows
                Rectangle {
                    id: winReqCard
                    width: parent.width - winDisc.width - 12; height: winReq.implicitHeight + 16
                    radius: Look.heroR
                    readonly property var hero: Look.heroOf("#2563EB")
                    border.width: 1; border.color: hero.border
                    gradient: Gradient { GradientStop { position: 0; color: winReqCard.hero.a } GradientStop { position: 1; color: winReqCard.hero.b } }
                    Column {
                        id: winReq
                        x: 10; y: 8; width: parent.width - 20
                        Repeater {
                            model: [
                                { icon: Look.icons.chip, title: qsTr("A security chip (TPM 2.0)"), text: qsTr("A virtual one of its own, kept in the VM’s folder. BitLocker and Windows Hello keys stay with this VM."), chip: qsTr("Added"), tone: "ok" },
                                { icon: Look.icons.shield, title: qsTr("Secure Boot"), text: qsTr("Firmware with Microsoft’s keys, as on a new PC."), chip: qsTr("On"), tone: "ok" },
                                { icon: Look.icons.vm, title: qsTr("%1 cores, %2 GB memory, %3 GB disk").arg(page.cores).arg(page.memoryGB).arg(page.diskGB), text: qsTr("What Windows 11 asks for. Change it later in Overview."), chip: qsTr("Set"), tone: page.cores >= 2 && page.memoryGB >= 4 && page.diskGB >= 64 ? "ok" : "warn" },
                                { icon: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 10a2 2 0 1 0 0 4a2 2 0 1 0 0-4z", title: qsTr("Drivers disc (virtio-win)"), text: qsTr("Faster disk and network, shared folders and a screen that follows the window. An optional download, its size shown first: not in this version yet."), chip: qsTr("Later"), tone: "none" },
                                { icon: Look.icons.key, title: qsTr("Windows itself"), text: qsTr("The disc image from Microsoft’s site, and your own licence. Ferrix brings neither."), chip: qsTr("Yours"), tone: "warn" }
                            ]
                            delegate: Item {
                                id: reqRow
                                required property var modelData
                                required property int index
                                width: winReq.width; height: Math.max(44, reqText.implicitHeight + 16)
                                Rectangle { visible: reqRow.index > 0; width: parent.width; height: 1; color: Look.line }
                                Rectangle {
                                    id: reqIcon
                                    x: 4; anchors.verticalCenter: parent.verticalCenter
                                    width: 28; height: 28; radius: Look.square ? 0 : 7
                                    color: Look.mono ? Look.paper : winReqCard.hero.soft
                                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                    PathIcon { anchors.centerIn: parent; path: reqRow.modelData.icon; size: 15; lineWidth: 2; color: Look.mono ? Look.ink : winReqCard.hero.mid }
                                }
                                Column {
                                    id: reqText
                                    anchors.left: reqIcon.right; anchors.leftMargin: 10; anchors.right: reqChip.left; anchors.rightMargin: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    Text { width: parent.width; wrapMode: Text.Wrap; text: reqRow.modelData.title; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                    Text { width: parent.width; wrapMode: Text.Wrap; text: reqRow.modelData.text; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                                }
                                Pill { id: reqChip; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: reqRow.modelData.chip; tone: reqRow.modelData.tone; strong: true }
                            }
                        }
                    }
                }
                Rectangle {
                    id: winDisc
                    anchors.right: parent.right
                    width: 250; height: winDiscCol.implicitHeight + 20
                    radius: Look.heroR
                    color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Column {
                        id: winDiscCol
                        x: 10; y: 10; width: parent.width - 20
                        spacing: 8
                        VmPicture { width: parent.width; height: Math.round(width * 0.56); look: "win"; dim: page.disc === "" }
                        Text { width: parent.width; elide: Text.ElideMiddle; text: page.disc === "" ? qsTr("No Windows 11 disc image found") : page.facts.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: page.disc === "" ? qsTr("Download it from Microsoft’s site (%1), then choose it below.").arg(Machines.hostArch === "aarch64" ? qsTr("Windows 11 for Arm") : qsTr("Windows 11, x64"))
                                                   : Machines.niceSize(page.facts.size) + " · " + qsTr("in %1").arg(page.facts.folder)
                            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                        Pill { visible: page.disc !== ""; text: page.facts.fits ? qsTr("Made for this computer’s chip (%1)").arg(Machines.hostArchWords) : qsTr("Made for %1 chips").arg(page.facts.archWords || "?"); tone: page.facts.fits ? "ok" : "bad"; icon: page.facts.fits ? "ok" : "warn" }
                    }
                }
            }

            // ---- the disc image (or Ferrix image) ----
            Rectangle {
                width: parent.width
                visible: page.source !== "ready"
                height: discCol.implicitHeight + 24
                radius: Look.heroR
                color: Look.card; border.width: 1; border.color: Look.cardBorder
                Column {
                    id: discCol
                    x: 14; y: 12; width: parent.width - 28
                    spacing: 8
                    Text {
                        text: page.source === "ferrix" ? qsTr("FERRIX IMAGE") : qsTr("DISC IMAGE")
                        color: Look.heroOf(page.vmHue).ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    // The chosen one, as Lockers read it
                    Row {
                        visible: page.disc !== ""
                        width: parent.width
                        spacing: 12
                        Rectangle {
                            width: 40; height: 40; radius: Look.square ? 0 : 20
                            color: Look.mono ? Look.paper : Look.heroOf(page.vmHue).soft
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            PathIcon { anchors.centerIn: parent; path: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 10a2 2 0 1 0 0 4a2 2 0 1 0 0-4z"; size: 22; lineWidth: 1.8; color: Look.mono ? Look.ink : Look.heroOf(page.vmHue).mid }
                        }
                        Column {
                            width: parent.width - 52
                            spacing: 3
                            Text { width: parent.width; elide: Text.ElideMiddle; text: page.facts.name || ""; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: Machines.niceSize(page.facts.size || 0) + " · " + qsTr("in %1").arg(page.facts.folder || "")
                                      + (page.facts.os ? " · " + qsTr("Lockers read it: %1").arg(page.facts.os) : "")
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Row {
                                spacing: 6
                                Pill {
                                    text: !page.facts.arch ? qsTr("Its chip couldn’t be read: it may not start")
                                          : !page.facts.fits ? qsTr("Made for %1 chips").arg(page.facts.archWords)
                                          : Machines.kvm ? qsTr("Made for this computer’s chip (%1): full speed").arg(Machines.hostArchWords)
                                          : qsTr("Made for this chip (%1); no hardware virtualisation here, so it runs emulated").arg(Machines.hostArchWords)
                                    tone: !page.facts.arch ? "warn" : !page.facts.fits ? "bad" : Machines.kvm ? "ok" : "warn"
                                    icon: page.facts.fits && Machines.kvm ? "ok" : "warn"
                                }
                            }
                        }
                    }
                    // Another chip
                    Rectangle {
                        visible: page.disc !== "" && !!page.facts.arch && !page.facts.fits
                        width: parent.width; height: otherText.implicitHeight + 16
                        radius: Look.ir
                        color: Look.tone("warn").soft
                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        Text {
                            id: otherText
                            x: 10; y: 8; width: parent.width - 20; wrapMode: Text.Wrap
                            text: qsTr("Made for %1 chips. Virtual machines for another chip run emulated: they work, but much slower, and come later as a second add-on.").arg(page.facts.archWords || "")
                            color: Look.tone("warn").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    // What's here to choose from
                    Text {
                        visible: Machines.discs.length > 0
                        text: page.disc === "" ? qsTr("Found on this computer:") : qsTr("Or another one:")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Repeater {
                        model: Machines.discs.filter(d => d.path !== page.disc && (page.source === "ferrix" ? d.kind === "ferrix" : d.kind !== "ferrix")).slice(0, 4)
                        delegate: Rectangle {
                            id: found
                            required property var modelData
                            width: discCol.width; height: 34
                            radius: Look.rowR
                            color: foundMouse.containsMouse ? Theme.c.hover : "transparent"
                            Text {
                                x: 8; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 180; elide: Text.ElideMiddle
                                text: found.modelData.name
                                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                            }
                            Text {
                                anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                                text: (found.modelData.os || "") + " · " + Machines.niceSize(found.modelData.size) + (found.modelData.fits ? "" : " · " + found.modelData.archWords)
                                color: found.modelData.fits ? Theme.c.muted : Look.tone("warn").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: found.modelData.name
                            MouseArea { id: foundMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.choose(found.modelData.path) }
                        }
                    }
                    Row {
                        width: parent.width
                        spacing: 8
                        Field {
                            id: pathField
                            width: parent.width - useButton.width - 8
                            placeholder: page.source === "ferrix" ? qsTr("A Ferrix image’s file (…/ferrix_0.9.raw)") : qsTr("A disc image’s file (~/Downloads/….iso)")
                            onAccepted: page.choose(text.replace(/^~/, Machines.homePath()))
                        }
                        PushButton { id: useButton; text: qsTr("Use this file"); enabled: pathField.text.trim() !== ""; onClicked: page.choose(pathField.text.trim().replace(/^~/, Machines.homePath())) }
                    }
                }
            }

            // ---- ready-made Linux ----
            Rectangle {
                width: parent.width
                visible: page.source === "ready"
                height: readyCol.implicitHeight + 24
                radius: Look.heroR
                color: Look.card; border.width: 1; border.color: Look.cardBorder
                Column {
                    id: readyCol
                    x: 14; y: 12; width: parent.width - 28
                    spacing: 10
                    Text { text: qsTr("READY-MADE, NO INSTALLING"); color: Look.heroOf("#16A34A").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Row {
                        spacing: 8
                        Repeater {
                            model: Machines.readyMade
                            delegate: Rectangle {
                                id: sys
                                required property var modelData
                                readonly property bool on: page.ready === modelData.key
                                width: 230; height: 54
                                radius: Look.ir
                                color: on ? Look.accentSoft : (sysMouse.containsMouse ? Theme.c.hover : Look.cardSolid)
                                border.width: on ? 2 : 1; border.color: on ? Look.accent : Look.cardBorder
                                Tile { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 34; letter: sys.modelData.letter; hue: sys.modelData.hue }
                                Column {
                                    x: 52; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 60
                                    Text { text: sys.modelData.name + " " + sys.modelData.version; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                    Text { text: sys.modelData.note + " · " + Machines.niceSize(sys.modelData.size); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                                }
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: sys.modelData.name + " " + sys.modelData.version
                                MouseArea { id: sysMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { page.ready = sys.modelData.key; page.rename() } }
                            }
                        }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Downloaded from %1’s own site (%2), with your account made inside at its first start. Choose its password:")
                              .arg(page.readyChoice.name || "").arg(Machines.niceSize(page.readyChoice.size || 0))
                        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Row {
                        spacing: 8
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Password inside"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        Field { id: pw; width: 220; input.echoMode: TextInput.Password; onEdited: page.password = text }
                    }
                }
            }

            // ---- what it may use ----
            VmResources {
                width: parent.width
                cores: page.cores; memoryGB: page.memoryGB; diskGB: page.diskGB
                showDisk: true
                onCoresPicked: (n) => page.cores = n
                onMemoryPicked: (n) => page.memoryGB = n
                onDiskPicked: (n) => page.diskGB = n
            }
        }
    }

    // ---- name, network, go ----
    Row {
        id: bottomRow
        anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        x: 18; width: parent.width - 36
        height: 34
        spacing: 10
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Name"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        Field {
            id: nameField
            anchors.verticalCenter: parent.verticalCenter
            width: 160
            text: page.name
            warn: page.problem !== "" && page.problem.indexOf(qsTr("name")) >= 0
            onEdited: { page.nameTouched = true; page.name = text }
        }
        Segmented {
            anchors.verticalCenter: parent.verticalCenter
            options: [{ label: qsTr("Online, through the app firewall"), value: "online" }, { label: qsTr("No network"), value: "none" }]
            current: page.network
            onPicked: (v) => page.network = v
        }
        Item { width: Math.max(0, bottomRow.width - nameField.width - 520 - goButton.width - cancelButton.width - problemText.width); height: 1 }
        Text {
            id: problemText
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, 260); elide: Text.ElideRight
            visible: page.problem !== "" && Machines.qemu
            text: page.problem
            color: Look.tone("warn").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        PushButton { id: cancelButton; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Cancel"); onClicked: win.go("vms") }
        PushButton {
            id: goButton
            anchors.verticalCenter: parent.verticalCenter
            primary: true
            enabled: page.problem === "" && Machines.qemu && !page.busy
            text: page.windows ? qsTr("Make the Windows VM") : qsTr("Make it and start")
            onClicked: {
                if (page.source === "ready") win.whenDownloading(page.readyChoice.os, Machines.niceSize(page.readyChoice.size), () => Machines.create(page.spec))
                else Machines.create(page.spec)
            }
        }
    }

    // ---- while it's made ----
    Rectangle {
        anchors.fill: parent
        visible: !!page.making.name
        color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : Qt.rgba(0, 0, 0, 0.18)
        radius: Theme.t.panelRadius
        MouseArea { anchors.fill: parent }
        Glass {
            kind: "menu"
            anchors.centerIn: parent
            width: 420; height: makeCol.implicitHeight + 36
            Column {
                id: makeCol
                x: 18; y: 18; width: parent.width - 36
                spacing: 10
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.making.step === "failed" ? qsTr("%1 wasn’t made").arg(page.making.name) : page.making.step === "done" ? qsTr("%1 is ready").arg(page.making.name) : qsTr("Making %1").arg(page.making.name)
                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.making.step === "failed" ? (page.making.error || "") : (page.making.text || "")
                    color: page.making.step === "failed" ? Look.tone("bad").ink : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Rectangle {
                    visible: page.making.step !== "failed"
                    width: parent.width; height: 8; radius: Look.square ? 0 : 4
                    color: Look.track
                    Rectangle {
                        width: parent.width * (page.making.progress >= 0 ? page.making.progress : 0.35); height: parent.height
                        radius: parent.radius; color: Look.accentFill
                        SequentialAnimation on x {
                            running: page.making.progress < 0 && page.making.step !== "done" && !Theme.reduceMotion
                            loops: Animation.Infinite
                            NumberAnimation { from: 0; to: 420 * 0.6; duration: Theme.durRun }
                            NumberAnimation { from: 420 * 0.6; to: 0; duration: Theme.durRun }
                        }
                    }
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { visible: page.making.step === "failed"; text: qsTr("Close"); onClicked: Machines.dismissMaking() }
                    PushButton { visible: page.making.step === "done"; text: qsTr("Show it"); primary: true; onClicked: { const n = page.making.name; Machines.dismissMaking(); win.go("vm", n) } }
                }
            }
        }
    }
}
