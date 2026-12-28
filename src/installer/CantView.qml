import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Installer

// A package that needs the system itself (its own kernel driver, a service
// run as administrator, a printer driver…): why it can't go in, as a
// picture, and the other way that fits it.
FocusScope {
    id: view
    required property var info
    signal closeRequested()
    signal otherWayRequested()
    signal backRequested()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string name: info.name || ""
    readonly property var needs: info.needs || []
    readonly property string what: info.needsWhat || "system"
    // A Windows program: refused (why, from the file), or it failed (zirah-windows' words; "runtime":
    // this copy of Zirah has no Windows apps)
    readonly property bool windows: info.kind === "windows"
    readonly property string refusal: (info.windows || {}).refusal || ""
    readonly property string failCode: Installer.failCode
    readonly property bool failed: windows && failCode !== ""
    readonly property bool hasWay: !windows || (!failed && (what === "drivers" || what === "store"))
    implicitHeight: col.implicitHeight + 20 + 16
    focus: true
    Keys.onEscapePressed: view.closeRequested()
    Keys.onReturnPressed: {
        if (view.failed && view.failCode !== "runtime") view.backRequested()
        else if (view.hasWay) view.otherWayRequested()
        else view.closeRequested()
    }

    // The other way, for each kind of package
    readonly property var way: ({
        vpn: { d: Look.icons.vpn, title: qsTr("Network › VPN"), button: qsTr("Open Network › VPN"),
               text: qsTr("Zirah connects to WireGuard and OpenVPN servers itself. Ask %1’s makers for a WireGuard or OpenVPN file, then open it.").arg(view.name) },
        // (a maker's .rpm: its .deb goes into the printer box, src/printbox)
        printer: { d: Look.icons.printer, title: qsTr("Printers & Scanners"), button: qsTr("Open Printers & Scanners"),
                   text: view.info.kind === "rpm" ? qsTr("If the maker has a .deb of this driver (for Debian or Ubuntu), open that one: it goes into Zirah’s printer box. Most printers print without any driver, and Printers & Scanners finds yours.")
                                                  : qsTr("Most printers print without a driver, and Zirah’s own free Printer drivers know most of the rest. Printers & Scanners finds yours and offers the driver it needs.") },
        scanner: { d: Look.icons.printer, title: qsTr("Printers & Scanners"), button: qsTr("Open Printers & Scanners"),
                   text: view.info.kind === "rpm" ? qsTr("If the maker has a .deb of this driver (for Debian or Ubuntu), open that one: it goes into Zirah’s printer box. Most scanners work without any driver; find yours in Printers & Scanners.")
                                                  : qsTr("Most network and USB scanners work without a driver, and Zirah’s free Printer drivers bring HP’s scanner part. Find yours in Printers & Scanners.") },
        graphics: { d: Look.icons.drivers, title: qsTr("Drivers"), button: qsTr("Open Drivers"),
                    text: qsTr("Graphics drivers come as Zirah’s own signed add-ons, made for each Zirah version.") },
        drivers: { d: Look.icons.drivers, title: qsTr("Drivers"), button: qsTr("Open Drivers"),
                   text: qsTr("Drivers come as Zirah’s own signed add-ons, made for each Zirah version. Ask for one if yours isn’t there.") },
        winDrivers: { d: Look.icons.drivers, title: qsTr("Control Panel › Hardware"), button: qsTr("Open Hardware"),
                      text: qsTr("Zirah has drivers for most hardware built in. Hardware shows what’s working, and the drivers that can be added.") },
        winStore: { d: Look.icons.apps, title: qsTr("Zirah Store"), button: qsTr("Open Zirah Store"),
                    text: qsTr("Many apps from the Microsoft Store have a Zirah version, walled and updated by itself. Search for it there.") },
        virt: { d: Look.icons.box, title: qsTr("Lockers"), button: qsTr("Open Lockers"),
                text: qsTr("Lockers runs virtual machines, Linux boxes and containers.") },
        containers: { d: Look.icons.box, title: qsTr("Lockers"), button: qsTr("Open Lockers"),
                      text: qsTr("Lockers runs Docker images and compose files with Podman, walled, without a service run as administrator.") },
        server: { d: Look.icons.box, title: qsTr("A Linux box in Lockers"), button: qsTr("Open Lockers"),
                  text: qsTr("Server tools and services run in a container or a Linux box in Lockers, where they can’t change the system.") },
        system: { d: Look.icons.box, title: qsTr("A Linux box in Lockers"), button: qsTr("Open Lockers"),
                  text: qsTr("Tools that need their own Linux run in a Linux box in Lockers, as its administrator.") }
    })
    readonly property var chosen: windows ? (what === "store" ? way.winStore : way.winDrivers) : (way[what] || way.system)
    readonly property string kindWord: ({ vpn: qsTr("a VPN app"), printer: qsTr("a printer driver"), scanner: qsTr("a scanner driver"),
                                          graphics: qsTr("a graphics driver"), drivers: qsTr("a driver"), virt: qsTr("a virtualisation app"),
                                          containers: qsTr("a container engine"), server: qsTr("a server tool") })[what] || ""
    // What it would add, as pieces (a Windows program: what it is, stopped at what Windows apps run)
    readonly property var winPicture: ({
        driver: { d: Look.icons.chip, label: qsTr("A driver for Windows itself"), sys: qsTr("Windows apps"), sub: qsTr("Run programs, not drivers") },
        efi: { d: Look.icons.chip, label: qsTr("A part of starting the computer"), sys: qsTr("Windows apps"), sub: qsTr("Run programs, not start-up parts") },
        anticheat: { d: Look.icons.shield, label: qsTr("Anti-cheat inside Windows"), sys: qsTr("Windows apps"), sub: qsTr("Run without Windows’ inside") },
        msix: { d: Look.icons.apps, label: qsTr("A Microsoft Store package"), sys: qsTr("Windows apps"), sub: qsTr("Run programs and installers") },
        "16bit": { d: Look.icons.window, label: qsTr("A 16-bit program"), sys: qsTr("Windows apps"), sub: qsTr("Run 32-bit and 64-bit programs") },
        arm64: { d: Look.icons.chip, label: qsTr("Made for ARM computers"), sys: qsTr("This computer"), sub: qsTr("An Intel or AMD processor") },
        arch: { d: Look.icons.chip, label: qsTr("Made for another processor"), sys: qsTr("This computer"), sub: qsTr("Runs Intel and AMD programs") }
    })
    readonly property var winPiece: windows && !failed ? (winPicture[refusal] || null) : null
    readonly property var pieces: {
        if (windows) return winPiece ? [{ d: winPiece.d, label: winPiece.label }] : []
        const out = []
        if (needs.includes("kernel")) out.push({ d: Look.icons.chip, label: qsTr("Its own kernel driver") })
        if (needs.includes("firmware")) out.push({ d: Look.icons.chip, label: qsTr("Device firmware") })
        if (needs.includes("printer") || needs.includes("scanner")) out.push({ d: Look.icons.printer, label: needs.includes("printer") ? qsTr("A printer driver") : qsTr("A scanner driver") })
        if (needs.includes("service") || needs.includes("init")) out.push({ d: Look.icons.gear, label: qsTr("A service run as administrator") })
        if (needs.includes("setuid")) out.push({ d: Look.icons.key, label: qsTr("A helper with administrator rights") })
        if (needs.includes("pam")) out.push({ d: Look.icons.key, label: qsTr("A part of signing in") })
        if (needs.includes("script")) out.push({ d: Look.icons.gear, label: qsTr("Setup that changes the system") })
        return out.slice(0, 3)
    }

    Column {
        id: col
        x: 22; y: 20
        width: parent.width - 44
        spacing: 12

        Header {
            width: parent.width
            icon: view.info.icon || ""
            title: !view.windows ? qsTr("%1 can’t be installed on Zirah").arg(view.name)
                 : view.failCode === "runtime" ? qsTr("Windows apps aren’t here")
                 : view.failed ? qsTr("%1 wasn’t added").arg(view.name)
                 : qsTr("%1 can’t run on Zirah").arg(view.name)
            subtitle: [view.name + (view.info.version ? " " + view.info.version : ""), view.windows ? view.info.publisher || "" : view.kindWord, view.info.sizeText || ""]
                      .filter(s => s !== "").join(" · ")
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: view.failed ? Installer.error : view.info.reason || ""
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        }

        // Its pieces, stopped at the sealed system
        Item {
            visible: view.pieces.length > 0
            width: parent.width
            height: Math.max(64, view.pieces.length * 30 + 4, sys.height + 10)
            Column {
                id: piecesCol
                anchors.verticalCenter: parent.verticalCenter
                width: 214
                spacing: 6
                Repeater {
                    model: view.pieces
                    delegate: Rectangle {
                        required property var modelData
                        width: piecesCol.width; height: 24
                        radius: view.c.square ? 0 : 6
                        color: view.c.card
                        border.width: 1; border.color: view.c.cardBorder
                        PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; path: modelData.d; color: view.c.muted }
                        Text { x: 27; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 33; elide: Text.ElideRight; text: modelData.label; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
            // The dashed way in, crossed off
            Shape {
                id: joins
                x: piecesCol.width + 6; y: 0
                width: sys.x - x - 26; height: parent.height
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: view.c.muted; strokeWidth: 1.5; fillColor: "transparent"
                    strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]
                    PathSvg {
                        path: {
                            const n = view.pieces.length, h = joins.height, w = joins.width
                            const top = (h - (n * 30 - 6)) / 2
                            let p = ""
                            for (let i = 0; i < n; ++i) {
                                const y = top + 12 + i * 30
                                p += "M0 " + y + " C" + (w * 0.5) + " " + y + " " + (w * 0.5) + " " + (h / 2) + " " + w + " " + (h / 2) + " "
                            }
                            return p
                        }
                    }
                }
            }
            PathIcon {
                x: sys.x - 22; anchors.verticalCenter: parent.verticalCenter
                size: 13; lineWidth: 2.6; path: Look.icons.cross; color: Look.bad
            }
            Rectangle {
                id: sys
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                // as tall as its words (a two-line "Sealed and checked at every start" was cut off)
                width: 142; height: Math.max(54, sysWords.implicitHeight + 14)
                radius: view.c.square ? 0 : 9
                gradient: Gradient {
                    GradientStop { position: 0; color: Look.mono ? Look.ink : view.t.dark ? "#3F3F46" : "#475569" }
                    GradientStop { position: 1; color: Look.mono ? Look.ink : view.t.dark ? "#27272A" : "#1E293B" }
                }
                PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 17; lineWidth: 2; path: view.winPiece ? Look.icons.window : Look.icons.lock; color: Look.mono ? Look.paper : "#FFFFFF" }
                Column {
                    id: sysWords
                    x: 34; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 42
                    Text { text: view.winPiece ? view.winPiece.sys : qsTr("Zirah’s system"); color: Look.mono ? Look.paper : "#FFFFFF"; font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: view.winPiece ? view.winPiece.sub : qsTr("Sealed and checked at every start"); color: Look.mono ? Look.paper : Qt.rgba(1, 1, 1, 0.75); font.family: view.t.font; font.pixelSize: Theme.fs(10) }
                }
            }
        }

        // The other way
        Rectangle {
            visible: view.hasWay
            readonly property var tone: Look.hue("#0E7490")
            width: parent.width
            height: wayCol.implicitHeight + 22
            radius: view.c.square ? 0 : 10
            color: tone.bg
            border.width: 1; border.color: tone.border
            Rectangle {
                id: wayIcon
                x: 12; y: 12
                width: 32; height: 32; radius: view.c.square ? 0 : 8
                color: Look.mono ? Look.paper : Look.alpha("#0E7490", 0.16)
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; path: view.chosen.d; color: parent.parent.tone.ink }
            }
            Column {
                id: wayCol
                x: 54; y: 11
                width: parent.width - 66
                spacing: 2
                Text { text: qsTr("THE OTHER WAY"); color: parent.parent.tone.ink; font.family: view.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold; font.letterSpacing: 0.7 }
                Text { text: view.chosen.title; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: view.chosen.text; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5) }
            }
        }

        // Others like it
        Text {
            visible: !view.windows
            text: qsTr("Other packages like this, and where to go instead")
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        }
        Grid {
            visible: !view.windows
            width: parent.width
            columns: 2
            columnSpacing: 12; rowSpacing: 6
            Repeater {
                model: [{ d: Look.icons.printer, what: qsTr("Printer drivers"), go: qsTr("Printers & Scanners") },
                        { d: Look.icons.drivers, what: qsTr("Graphics drivers"), go: qsTr("Drivers’ add-ons") },
                        { d: Look.icons.box, what: qsTr("Virtual machines"), go: qsTr("Lockers") },
                        { d: Look.icons.box, what: qsTr("Server tools"), go: qsTr("a box in Lockers") }]
                delegate: Item {
                    required property var modelData
                    width: (col.width - 12) / 2; height: 18
                    PathIcon { y: 2; size: 13; lineWidth: 2; path: modelData.d; color: view.c.muted }
                    Text {
                        x: 20; width: parent.width - 20; elide: Text.ElideRight
                        textFormat: Text.StyledText
                        text: "<b>" + modelData.what + "</b> → " + modelData.go
                        color: view.c.text
                        font.family: view.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
        }
        Text {
            visible: (view.info.details || "") !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Found in it: %1").arg(view.info.details || "")
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(10.5)
        }

        Item {
            width: parent.width; height: 30
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton { text: qsTr("Close"); primary: !view.hasWay && !(view.failed && view.failCode !== "runtime"); onClicked: view.closeRequested() }
                PushButton { visible: view.failed && view.failCode !== "runtime"; text: qsTr("Try again"); primary: true; onClicked: view.backRequested() }
                PushButton { visible: view.hasWay; text: view.chosen.button; primary: true; onClicked: view.otherWayRequested() }
            }
        }
    }
}
