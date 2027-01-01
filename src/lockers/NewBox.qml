import QtQuick
import Zirah.Ui
import Zirah.Lockers

// Making a Linux box: pick a Linux, what it sees of your files (its own
// home, and only the folders you tick), what it can use, and a name. While
// it is made: getting the image, adding your account inside, finding its apps.
// The Electronics box is a Debian 13 box whose tools are installed inside it
// as it's made (with two optional extras), its USB and serial devices on.
Item {
    id: page
    property string system: "ubuntu"
    property string otherImage: ""
    property string name: Boxes.defaultName("ubuntu")
    property bool nameTouched: false
    property var shares: ({})               // folder name → "write" | "read"
    // Apps that need X11 work in a new box from the start (Xwayland is installed in it), but in
    // Alpine's: Zirah's X server needs glibc (26 Dec 2026, the user: "enable x11 by default")
    function x11For(key) { return Boxes.x11Available && key !== "alpine" }
    property var uses: ({ windows: true, sound: true, gpu: true, network: true, usb: false, x11: x11For("ubuntu"), licence: false, admin: true })
    property var extras: ({})               // the Electronics box's optional tools: key → true
    readonly property bool electronics: system === "electronics"
    readonly property var hw: Boxes.hardware
    readonly property var licenceId: Boxes.licenceId()
    property var facts: ({})                // the chosen image, from its registry
    readonly property var chosen: Boxes.systems.find(s => s.key === system) || ({})
    readonly property string image: system === "other" ? otherImage.trim() : (chosen.image || "")
    readonly property var spec: ({
        system: system, image: image, name: name.trim(),
        shares: Object.keys(shares).map(f => ({ path: Lockers.homePath() + "/" + f, write: shares[f] === "write" })),
        windows: uses.windows, sound: uses.sound, gpu: uses.gpu, network: uses.network, usb: uses.usb, admin: uses.admin,
        licence: uses.licence && uses.network, x11: uses.x11 && uses.windows, extras: Object.keys(extras).filter(k => extras[k])
    })
    readonly property string problem: Boxes.problemWith(spec)
    readonly property var making: Boxes.making
    readonly property var hero: Look.heroOf("#EA580C")

    function pick(key) {
        // The Electronics box comes with its devices on; the others with them off. X11 is on
        // but for Alpine (a choice of the person's stays, between two that can have it)
        const u = Object.assign({}, uses)
        if ((key === "electronics") !== (system === "electronics")) u.usb = key === "electronics"
        if (x11For(key) !== x11For(system)) u.x11 = x11For(key)
        uses = u
        system = key
        if (!nameTouched) name = Boxes.defaultName(key)
        check()
    }
    function check() {
        facts = ({})
        if (image !== "") Lockers.check(image)
    }
    Component.onCompleted: {
        if (Lockers.homeFolders().includes("Projects")) shares = ({ Projects: "write" })
        if (win.tab === "electronics") pick("electronics")
        else check()
    }
    // `zirah-lockers --page newBox --tab electronics` opens it with the Electronics box picked
    Connections { target: win; function onTabChanged() { if (win.tab === "electronics" && page.system !== "electronics") page.pick("electronics") } }
    Connections { target: Lockers; function onChecked(ref, f) { if (ref === page.image) page.facts = f } }

    PageHeader {
        id: head
        x: 18; y: 14; width: parent.width - 36
        title: qsTr("New Linux box")
        sub: qsTr("Apps made for another Linux, with their windows on Zirah’s desktop.")
    }

    // ---- the systems ----
    Grid {
        id: systems
        anchors.top: head.bottom; anchors.topMargin: 12
        x: 18
        width: parent.width - 36
        columns: Math.ceil(Boxes.systems.length / 2)
        spacing: 8
        Repeater {
            model: Boxes.systems
            delegate: Rectangle {
                id: sys
                required property var modelData
                readonly property bool on: page.system === modelData.key
                width: (systems.width - 8 * (systems.columns - 1)) / systems.columns; height: 54
                radius: Look.ir
                color: on ? Look.accentSoft : (sysMouse.containsMouse ? Theme.c.hover : Look.card)
                border.width: on ? 2 : 1
                border.color: on ? Look.accent : Look.cardBorder
                Tile { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 34; letter: sys.modelData.letter; hue: sys.modelData.hue; box: true }
                Column {
                    x: 52; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 52 - 22
                    Text { width: parent.width; elide: Text.ElideRight; text: sys.modelData.name + (sys.modelData.version ? " " + sys.modelData.version : ""); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: sys.modelData.note; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                }
                Rectangle {
                    visible: sys.on
                    anchors.right: parent.right; anchors.rightMargin: 7; y: 7
                    width: 16; height: 16; radius: Look.square ? 0 : 8
                    color: Look.accentFill
                    PathIcon { anchors.centerIn: parent; path: Look.icons.ok; size: 11; lineWidth: 3.5; color: Look.mono ? Look.paper : "#FFFFFF" }
                }
                MouseArea { id: sysMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.pick(sys.modelData.key) }
                Accessible.role: Accessible.RadioButton; Accessible.name: sys.modelData.name; Accessible.checked: sys.on
            }
        }
    }

    // ---- files and uses ----
    Item {
        id: middle
        anchors.top: systems.bottom; anchors.topMargin: 12
        anchors.left: parent.left; anchors.leftMargin: 18
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.bottom: bottomRow.top; anchors.bottomMargin: 12

        Rectangle {
            id: filesCard
            width: parent.width - usesCard.width - 12; height: parent.height
            radius: Look.heroR
            border.width: 1; border.color: page.hero.border
            gradient: Gradient { GradientStop { position: 0; color: page.hero.a } GradientStop { position: 1; color: page.hero.b } }
            clip: true
            Flickable {
                anchors.fill: parent; anchors.margins: 14
                contentHeight: filesCol.implicitHeight
                clip: true
                Column {
                    id: filesCol
                    width: parent.width
                    spacing: 8
                    // The Electronics box's tools: what comes, and two extras to tick
                    Text {
                        visible: page.electronics
                        text: qsTr("TOOLS INSTALLED INSIDE IT · %1 TO DOWNLOAD").arg(Boxes.electronics.size)
                        color: page.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Flow {
                        visible: page.electronics
                        width: filesCol.width
                        spacing: 5
                        Repeater {
                            model: page.electronics ? Boxes.electronics.tools : []
                            delegate: Pill { required property string modelData; tone: "info"; text: modelData }
                        }
                    }
                    Text {
                        visible: page.electronics
                        width: filesCol.width; wrapMode: Text.Wrap
                        text: qsTr("From Debian 13, downloaded inside the box as it’s made (%1 in the box); Zirah itself doesn’t change. KiCad, GTKWave and PulseView draw with their own toolkits.").arg(Boxes.electronics.installed)
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Repeater {
                        model: page.electronics ? Boxes.electronics.extras : []
                        delegate: Rectangle {
                            id: extra
                            required property var modelData
                            readonly property bool on: page.extras[modelData.key] === true
                            width: filesCol.width; height: 32
                            radius: Look.rowR
                            color: Look.mono ? Look.paper : (Look.dark ? Qt.rgba(1, 1, 1, 0.05) : (Look.unix ? "#D3D6DE" : Qt.rgba(1, 1, 1, 0.75)))
                            border.width: 1; border.color: Look.cardBorder
                            Rectangle {
                                x: 9; anchors.verticalCenter: parent.verticalCenter
                                width: 16; height: 16; radius: Look.square ? 0 : 4
                                color: extra.on ? Look.accentFill : "transparent"
                                border.width: extra.on && !Look.mono ? 0 : 1.5; border.color: Look.mono ? Look.ink : Look.cardBorder
                                PathIcon { anchors.centerIn: parent; visible: extra.on; path: Look.icons.ok; size: 11; lineWidth: 3.5; color: Look.mono ? Look.paper : "#FFFFFF" }
                            }
                            Text { x: 34; anchors.verticalCenter: parent.verticalCenter; text: extra.modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                            Text {
                                anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("+%1").arg(extra.modelData.size)
                                color: extra.on ? Look.accent : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onClicked: { const e = Object.assign({}, page.extras); e[extra.modelData.key] = !extra.on; page.extras = e }
                            }
                            Accessible.role: Accessible.CheckBox; Accessible.name: extra.modelData.name; Accessible.checked: extra.on
                        }
                    }
                    Item { width: 1; height: 6; visible: page.electronics }
                    Text { text: qsTr("WHAT IT SEES OF YOUR FILES"); color: page.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Row {
                        spacing: 10
                        Rectangle {
                            width: 40; height: 32; radius: Look.square ? 0 : 5
                            color: Look.mono ? Look.paper : (Theme.t.folderC1 || "#60A5FA")
                            border.width: Look.mono || Look.classic ? 1 : 0; border.color: Look.ink
                            PathIcon { anchors.centerIn: parent; path: Look.icons.term; size: 16; lineWidth: 2.4; color: Look.mono || Look.classic ? Look.ink : "#FFFFFF" }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            Text { text: qsTr("Its own home: Linux files › %1").arg(page.name.trim() || "…"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text { text: qsTr("Its apps keep their settings and files here, apart from yours."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                    Text { text: qsTr("Folders you share with it"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    Repeater {
                        model: Lockers.homeFolders().filter(f => f !== "Linux files" && f !== "Applications")
                        delegate: Rectangle {
                            id: share
                            required property string modelData
                            readonly property string how: page.shares[modelData] || ""
                            width: filesCol.width; height: 32
                            radius: Look.rowR
                            color: Look.mono ? Look.paper : (Look.dark ? Qt.rgba(1, 1, 1, 0.05) : (Look.unix ? "#D3D6DE" : Qt.rgba(1, 1, 1, 0.75)))
                            border.width: 1; border.color: Look.cardBorder
                            Rectangle {
                                x: 9; anchors.verticalCenter: parent.verticalCenter
                                width: 16; height: 16; radius: Look.square ? 0 : 4
                                color: share.how !== "" ? Look.accentFill : "transparent"
                                border.width: share.how !== "" && !Look.mono ? 0 : 1.5; border.color: Look.mono ? Look.ink : Look.cardBorder
                                PathIcon { anchors.centerIn: parent; visible: share.how !== ""; path: Look.icons.ok; size: 11; lineWidth: 3.5; color: Look.mono ? Look.paper : "#FFFFFF" }
                            }
                            Text { x: 34; anchors.verticalCenter: parent.verticalCenter; text: share.modelData; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                            Text {
                                anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                text: share.how === "write" ? qsTr("Read and write") : (share.how === "read" ? qsTr("Read only") : qsTr("Not shared"))
                                color: share.how !== "" ? Look.accent : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                // Not shared → read and write → read only → not shared
                                onClicked: {
                                    const next = Object.assign({}, page.shares)
                                    if (share.how === "") next[share.modelData] = "write"
                                    else if (share.how === "write") next[share.modelData] = "read"
                                    else delete next[share.modelData]
                                    page.shares = next
                                }
                            }
                            Accessible.role: Accessible.CheckBox; Accessible.name: share.modelData; Accessible.checked: share.how !== ""
                        }
                    }
                    Rectangle {
                        width: filesCol.width; height: neverText.implicitHeight + 16
                        radius: Look.rowR
                        color: Look.tone("ok").soft
                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        Row {
                            x: 10; y: 8; spacing: 8
                            PathIcon { path: Look.icons.lock; size: 15; lineWidth: 2.2; color: Look.tone("ok").ink }
                            Text { id: neverText; width: filesCol.width - 44; wrapMode: Text.Wrap; text: qsTr("Never: the rest of your home folder, Zirah’s own files, other boxes, your passwords."); color: Look.tone("ok").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                    Item { width: 1; height: 6 }
                    Text { text: qsTr("When you press Make the box"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    Row {
                        id: whenRow
                        spacing: 6
                        readonly property var stepsSaid: page.electronics
                            ? [qsTr("Gets the image, after showing its size"), qsTr("Adds your account inside, with sudo"), qsTr("Installs the tools, then finds their apps")]
                            : [qsTr("Gets the image, after showing its size"), qsTr("Adds your account inside, with sudo"), qsTr("Finds its apps for search and the dock")]
                        Repeater {
                            model: whenRow.stepsSaid
                            delegate: Rectangle {
                                required property string modelData
                                required property int index
                                width: (filesCol.width - 12) / 3; height: 52
                                radius: Look.rowR
                                color: Look.mono ? Look.paper : (Look.dark ? Qt.rgba(1, 1, 1, 0.05) : (Look.unix ? "#D3D6DE" : Qt.rgba(1, 1, 1, 0.75)))
                                border.width: 1; border.color: Look.cardBorder
                                Rectangle {
                                    x: 8; y: 8; width: 20; height: 20; radius: Look.square ? 0 : 10
                                    color: Look.mono ? Look.ink : page.hero.mid
                                    Text { anchors.centerIn: parent; text: String(index + 1); color: Look.mono ? Look.paper : "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                                }
                                Text { x: 34; y: 7; width: parent.width - 42; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            id: usesCard
            anchors.right: parent.right
            width: 296; height: parent.height
            radius: Look.ir + 2
            color: Look.card
            border.width: 1; border.color: Look.cardBorder
            // (its rows scroll inside it in a window too short for them all: a small
            // screen at 150 %, 960 × 566 between the top bar and the bottom)
            Flickable {
                id: usesFlick
                x: 14; y: 12; width: parent.width - 28; height: parent.height - 18
                contentWidth: width
                contentHeight: usesCol.implicitHeight
                clip: contentHeight > height + 0.5
                interactive: contentHeight > height + 0.5
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: usesCol
                    width: usesFlick.width
                    spacing: 4
                    Text { text: qsTr("WHAT IT CAN USE"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8; bottomPadding: 4 }
                    Repeater {
                        model: [
                            ["windows", "window", qsTr("Windows on your screen"), qsTr("Like any app’s")],
                            ["sound", "sound", qsTr("Sound"), qsTr("The top bar shows the microphone")],
                            ["gpu", "chip", qsTr("Graphics acceleration"), qsTr("For 3D, CAD and video apps")],
                            ["network", "globe", qsTr("Going online"), qsTr("Through the app firewall")],
                            ["usb", "usb", qsTr("USB and serial devices"), qsTr("Off: it can’t see what you plug in")],
                            ["x11", "layers", qsTr("Apps that need X11"), qsTr("KiCad, Vivado, older Quartus")],
                            ["licence", "key", qsTr("This computer’s network ID"), qsTr("For licences tied to this computer")],
                            ["admin", "shield", qsTr("Admin inside the box"), qsTr("sudo works inside the box only")]
                        ]
                        delegate: Item {
                            required property var modelData
                            width: parent.width; height: 34
                            Rectangle {
                                width: 26; height: 26; radius: Look.square ? 0 : 6
                                anchors.verticalCenter: parent.verticalCenter
                                color: Look.iconBg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                PathIcon { anchors.centerIn: parent; path: Look.icons[modelData[1]]; size: 15; lineWidth: 2.2; color: Theme.c.text }
                            }
                            Column {
                                x: 36; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 36 - 52
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData[2]; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                                Text {
                                    width: parent.width; elide: Text.ElideRight
                                    text: modelData[0] === "usb" && page.uses.usb
                                          ? (page.hw.computer ? qsTr("Probes, cables and serial ports")
                                                              : page.hw.strict ? qsTr("Turns it on for this computer (an administrator)") : qsTr("Turns it on for this computer"))
                                        : modelData[0] === "x11" && !Boxes.x11Available ? qsTr("Not in this copy of Zirah")
                                        : modelData[0] === "x11" && page.uses.x11
                                          ? (page.uses.windows ? qsTr("Their own X server, in this box only") : qsTr("Needs Windows on your screen"))
                                        : modelData[0] === "licence" && page.uses.licence
                                          ? (page.uses.network ? qsTr("%1 · %2 inside it").arg(page.licenceId.mac).arg(page.licenceId.hostname) : qsTr("Needs Going online"))
                                        : modelData[3]
                                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                            Toggle {
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                enabled: (modelData[0] !== "licence" || (page.licenceId.mac || "") !== "") && (modelData[0] !== "x11" || Boxes.x11Available)
                                checked: page.uses[modelData[0]]
                                onToggled: (on) => { const u = Object.assign({}, page.uses); u[modelData[0]] = on; page.uses = u }
                            }
                        }
                    }
                }
            }
            ScrollBar {
                flickable: usesFlick
                anchors.right: parent.right; anchors.rightMargin: 1
                anchors.top: usesFlick.top; anchors.bottom: usesFlick.bottom
            }
        }

        // ---- while it is made ----
        Rectangle {
            anchors.fill: parent
            visible: page.making.active === true || (page.making.error || "") !== ""
            radius: Look.heroR
            color: Look.cardSolid
            border.width: 1; border.color: Look.cardBorder
            Column {
                anchors.centerIn: parent
                width: Math.min(460, parent.width - 60)
                spacing: 14
                Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("Making %1").arg(page.making.name || ""); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 8
                    Repeater {
                        id: stepsRepeater
                        model: page.making.labels || [qsTr("Getting the image"), qsTr("Adding your account"), qsTr("Finding its apps")]
                        delegate: Rectangle {
                            id: stepBox
                            required property string modelData
                            required property int index
                            readonly property int step: page.making.step || 0
                            width: stepsRepeater.count > 3 ? 112 : 140; height: 54
                            radius: Look.ir
                            color: step > index + 1 ? Look.tone("ok").soft : (step === index + 1 ? Look.accentSoft : "transparent")
                            border.width: 1; border.color: step === index + 1 ? Look.accent : Look.cardBorder
                            Row {
                                anchors.centerIn: parent
                                spacing: 7
                                Rectangle {
                                    width: 20; height: 20; radius: Look.square ? 0 : 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: stepBox.step > stepBox.index + 1 ? Look.tone("ok").fill : (stepBox.step === stepBox.index + 1 ? Look.accentFill : Look.track)
                                    Text { anchors.centerIn: parent; text: stepBox.step > stepBox.index + 1 ? "✓" : String(stepBox.index + 1); color: Look.mono ? Look.paper : "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                                }
                                Text { anchors.verticalCenter: parent.verticalCenter; width: stepBox.width - 48; wrapMode: Text.Wrap; text: modelData; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                        }
                    }
                }
                // Progress while downloading: the image, and the Electronics box's tools
                readonly property bool downloading: ((page.making.step || 0) === 1 || ((page.making.labels || []).length > 3 && page.making.step === 3))
                Rectangle {
                    visible: parent.downloading && (page.making.error || "") === ""
                    width: parent.width; height: 8; radius: 4
                    color: Look.track
                    Rectangle { height: parent.height; radius: 4; width: parent.width * Math.max(0.03, page.making.progress || 0); color: Look.accentFill; Behavior on width { NumberAnimation { duration: Theme.dur } } }
                }
                Text {
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: (page.making.error || "") !== "" ? page.making.text + " " + page.making.error : (page.making.detail && parent.downloading ? page.making.detail : (page.making.text || ""))
                    color: (page.making.error || "") !== "" ? Look.tone("bad").ink : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
    }

    // ---- name, size, and Make ----
    Row {
        id: bottomRow
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        x: 18; width: parent.width - 36
        spacing: 10
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Name"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        Field { id: nameField; width: 150; text: page.name; onEdited: { page.name = text; page.nameTouched = true } }
        Field {
            visible: page.system === "other"
            width: 250; mono: true
            placeholder: "quay.io/toolbx/ubuntu-toolbox:24.04"
            onEdited: { page.otherImage = text; checkTimer.restart() }
            Timer { id: checkTimer; interval: 600; onTriggered: page.check() }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: bottomRow.width - 150 - (page.system === "other" ? 260 : 0) - makeButton.width - 80
            wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            text: page.problem !== "" && page.name.trim() !== "" ? page.problem
                  : page.image === "" ? ""
                  : page.facts.ok === undefined ? qsTr("Asking %1 about %2…").arg(page.image.split("/")[0]).arg(page.image.split("/").pop())
                  : !page.facts.ok ? qsTr("%1: %2").arg(page.image).arg(page.facts.error)
                  : !page.facts.fits ? ((page.facts.arches || []).length
                        ? qsTr("%1 is made only for %2 computers, so it can’t run on this one.")
                              .arg(page.system === "other" ? page.image : page.chosen.name)
                              .arg(page.facts.arches.map(a => a === "amd64" ? qsTr("Intel and AMD") : a === "arm64" ? qsTr("ARM") : a).join(", "))
                        : qsTr("%1 isn’t made for this computer’s chip.").arg(page.image))
                  : page.electronics ? qsTr("From %1 · %2, and %3 of tools, to download.").arg(page.image).arg(Lockers.hasImage(page.image) ? qsTr("here already") : Lockers.niceSize(page.facts.size)).arg(Boxes.electronics.size)
                  : qsTr("From %1 · %2 to download (once; boxes made from it later share it).").arg(page.image).arg(Lockers.niceSize(page.facts.size))
            color: page.problem !== "" && page.name.trim() !== "" || (page.facts.ok === false) || (page.facts.fits === false) ? Look.tone("warn").ink : Theme.c.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        PushButton {
            id: makeButton
            text: qsTr("Make the box"); primary: true
            enabled: page.problem === "" && page.facts.ok === true && page.facts.fits !== false && page.making.active !== true
            onClicked: {
                const go = () => Boxes.make(page.spec)
                if (page.electronics) {
                    // The tools are a download too (inside the box)
                    const extra = Boxes.electronics.extras.filter(e => page.extras[e.key]).map(e => "+" + e.size).join(" ")
                    win.whenDownloading(Lockers.hasImage(page.image) ? qsTr("the electronics tools") : qsTr("%1 and the electronics tools").arg(page.image),
                                        Boxes.electronics.size + (extra ? " " + extra : ""), go)
                } else if (Lockers.hasImage(page.image)) go()
                else win.whenDownloading(page.image, page.facts.size ? Lockers.niceSize(page.facts.size) : "", go)
            }
        }
    }
}
