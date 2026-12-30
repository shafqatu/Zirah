import QtQuick
import Zirah.Ui
import Zirah.InstallZirah

// Step 1, Before you start: what's on the stick, and what was found on this
// computer, in tiles, before anything changes
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var f: Setup.facts
    readonly property var disk: host ? host.disk : null
    readonly property var battery: f.battery || {}

    // What each tile says: [hue, icon, name, detail, pill kind, pill, meter (0–1 or -1), meter colour, meter label, aside]
    readonly property var checks: {
        const out = []
        // Power
        const b = page.battery
        if (!b.present) out.push(["#F59E0B", "M9 2v6 M15 2v6 M6 8h12v4a6 6 0 0 1-12 0z M12 18v4", qsTr("Plugged in to power"),
                                  qsTr("No battery here: it runs on mains power, so nothing can run out."), "ok", qsTr("Ready"), -1, "", "", ""])
        else if (b.onPower) out.push(["#F59E0B", "M9 2v6 M15 2v6 M6 8h12v4a6 6 0 0 1-12 0z M12 18v4", qsTr("Plugged in to power"),
                                      qsTr("Charging. Keep it plugged in until Zirah is installed."), "ok", qsTr("Ready"),
                                      b.percent / 100, Look.tone.ok.fill, qsTr("Battery %1%").arg(b.percent), ""])
        else out.push(["#F59E0B", "M9 2v6 M15 2v6 M6 8h12v4a6 6 0 0 1-12 0z M12 18v4", qsTr("Plug in to power"),
                       qsTr("It’s on its battery. Plug it in: installing shouldn’t stop halfway."), b.percent < 50 ? "bad" : "warn", qsTr("Plug in"),
                       b.percent / 100, b.percent < 30 ? Look.tone.bad.fill : Look.tone.warn.fill, qsTr("Battery %1%").arg(b.percent), ""])
        // Room on a disk
        const need = Setup.gb(40e9)
        if (Setup.loading && !page.disk) out.push(["#0EA5E9", "M3 7h18v10H3z M7 13h5 M17 13h.01", qsTr("Space for Zirah"),
                                                  qsTr("Looking at the disks…"), "none", qsTr("Looking"), -1, "", "", ""])
        // An SSD the firmware's RAID mode hides (Setup's hiddenSsds) is why there's no disk, or one more disk
        else if (!page.disk && f.hiddenSsds > 0 && !Setup.disksError)
            out.push(["#0EA5E9", "M3 7h18v10H3z M7 13h5 M17 13h.01", qsTr("Space for Zirah"),
                      qsTr("No disk here has the %1 Zirah needs: the firmware’s RAID mode (Intel RST) hides %n SSD(s) from Linux.", "", f.hiddenSsds).arg(need),
                      "bad", qsTr("Hidden", "an SSD the firmware hides"), -1, "", "",
                      qsTr("Set the storage mode to AHCI in the computer’s start-up settings; if Windows is on this computer, prepare Windows for it first.")])
        else if (!page.disk) out.push(["#0EA5E9", "M3 7h18v10H3z M7 13h5 M17 13h.01", qsTr("Space for Zirah"),
                                       Setup.disksError || (Setup.medium === "disc" ? qsTr("No disk here has the %1 Zirah needs.") : qsTr("No disk here has the %1 Zirah needs. The stick it runs from doesn’t count.")).arg(need),
                                       "bad", qsTr("No room"), -1, "", "", ""])
        else {
            const d = page.disk, w = d.windows || {}
            const used = w.found ? (w.used || 0) : Math.max(0, d.size - (d.freeBytes || 0))
            out.push(["#0EA5E9", "M3 7h18v10H3z M7 13h5 M17 13h.01", qsTr("Space for Zirah"),
                      qsTr("Needs %1. %2 has %3 free of %4.").arg(need).arg(d.model).arg(Setup.gb(d.size - used)).arg(Setup.gb(d.size))
                      + (f.hiddenSsds > 0 ? " " + qsTr("The firmware’s RAID mode (Intel RST) hides %n more SSD(s) from Linux.", "", f.hiddenSsds) : ""),
                      "ok", qsTr("Enough"), Math.max(0.02, used / d.size), Look.dsk.winUsed,
                      w.found ? qsTr("%1 used by Windows").arg(Setup.gb(used)) : used > 1e9 ? qsTr("%1 in use").arg(Setup.gb(used)) : qsTr("Empty"), ""])
        }
        // Secure Boot
        if (!f.uefi) out.push(["#16A34A", "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5", qsTr("Starts the old way"),
                               qsTr("This computer starts with BIOS. Zirah needs UEFI: turn it on in the computer’s settings."), "bad", qsTr("No UEFI"), -1, "", "", ""])
        else if (f.secureBoot) out.push(["#16A34A", "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5", qsTr("Secure Boot is on"),
                                         f.mokEnrolled ? qsTr("This computer trusts Zirah’s key already: nothing to confirm at the next start.")
                                                       : qsTr("Zirah brings its own key. You confirm it once, at the next start."), "ok", qsTr("On"), -1, "", "",
                                         qsTr("If it’s off: Zirah works, and you can turn it on later.")])
        else if (f.secureBootCapable) out.push(["#16A34A", "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5", qsTr("Secure Boot is off"),
                       f.mokEnrolled ? qsTr("Zirah works without it, and this computer trusts Zirah’s key already.")
                                     : qsTr("Zirah works without it, and gets this PC ready for it: you confirm Zirah’s key once, at the next start."),
                       "none", qsTr("Off"), -1, "", "",
                       qsTr("Then you can turn it on whenever you like, in the computer’s settings.")])
        else out.push(["#16A34A", "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5", qsTr("No Secure Boot"),
                       qsTr("This computer has no Secure Boot. Zirah is still sealed and checked at every start."), "none", qsTr("None"), -1, "", "", ""])
        // The security chip
        if (f.tpm) out.push(["#8B5CF6", "M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4", qsTr("Security chip (TPM 2.0)"),
                             qsTr("Locks the disk to this computer, so it unlocks by itself here and nowhere else."), "ok", qsTr("Found"), -1, "", "", ""])
        else out.push(["#8B5CF6", "M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4", qsTr("No security chip"),
                       qsTr("The disk is still encrypted; it asks for its password at each start instead."), "warn", qsTr("Not found"), -1, "", "", ""])
        // Internet
        out.push(["#64748B", "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9S9.5 5.6 12 3z",
                  qsTr("Internet"), Setup.medium === "disc" ? qsTr("Everything is on the DVD. Updates come once you’re online.") : qsTr("Everything is on the stick. Updates come once you’re online."), "none", qsTr("Not needed"), -1, "", "", ""])
        // The stick itself: a development image runs from its stick but has no
        // sealed system to copy (the helper refuses it), so it says so here,
        // first, in the last tile's place (Acer, 16 Dec 2026)
        if (page.notInstallable) out.push(["#DC2626", "M8 2h8v6H8z M6 8h12v13H6z M10 4v2 M14 4v2 M9.5 12.5l5 5 M14.5 12.5l-5 5",
                                         qsTr("This stick can’t install"),
                                         qsTr("It holds a development Zirah, for trying it out. Installing needs a stick made from Zirah’s install image."),
                                         "bad", qsTr("Can’t install"), -1, "", "", qsTr("You can keep using Zirah from this stick as it is.")])
        return out
    }
    // Facts say "sealed" only when /usr is dm-verity's (an install image); unknown counts as fine
    readonly property bool notInstallable: f.sealed === false
    readonly property bool ready: !!page.disk && f.uefi === true && !page.notInstallable

    // Above the footer with room to spare: in English at the usual size it
    // fits without scrolling at 1280 × 800 and 1440 × 900, a beta's note in
    // the picture included (the lower tiles ended on the footer's line in
    // 0.9.8, and a beta's went under it); taller words scroll
    PageBody {
        anchors.fill: parent
        footerRoom: 47 + 14
        Column {
            width: parent.width
            spacing: 12

            Hero {
                width: parent.width
                // (as tall as its words when they need more: the three tags wrap in a narrow
                // window and in longer languages, and ran out of the box; 24 Dec 2026)
                height: Math.max(206, heroWords.implicitHeight + 24)
                hue: Look.installHue
                LaptopPic { x: 24; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    id: heroWords
                    x: 24 + 250 + 24
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 24
                    spacing: 4
                    Text {
                        text: (Setup.facts.version ? qsTr("ZIRAH %1 · ").arg(Setup.facts.version) : qsTr("ZIRAH · ")) + (Setup.facts.stick ? qsTr("ON THIS USB STICK") : qsTr("ON THIS COMPUTER"))
                        color: Look.hero(Look.installHue).ink
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Text {
                        // (on two lines in a longer language, inside the box)
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Install Zirah on this computer")
                        color: page.k.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(25); font.weight: Font.DemiBold; font.letterSpacing: -0.2
                    }
                    Text {
                        width: Math.min(parent.width, 440)
                        wrapMode: Text.Wrap
                        lineHeight: 1.3
                        text: Setup.medium === "disc" ? qsTr("Zirah is copied from this DVD onto the computer’s disk. You make your account when Zirah first starts.")
                              : qsTr("Zirah is copied from this stick onto the computer’s disk. You make your account when Zirah first starts.")
                        color: page.k.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    // A beta or release candidate says so before anything is
                    // copied (scripts/release.conf; 16 Dec 2026)
                    Row {
                        visible: Setup.facts.stage === "beta" || Setup.facts.stage === "rc"
                        width: Math.min(parent.width, 440)
                        spacing: 7
                        PathIcon { y: 1; size: 14; lineWidth: 2.2; color: Look.hero(Look.installHue).ink
                                   path: "M9 3h6 M10 3v6L4.5 18.5A1.6 1.6 0 0 0 5.9 21h12.2a1.6 1.6 0 0 0 1.4-2.5L14 9V3 M7.5 15h9" }
                        Text {
                            width: parent.width - 21
                            wrapMode: Text.Wrap
                            lineHeight: 1.3
                            text: Setup.facts.stage === "rc"
                                  ? qsTr("This is a release candidate of Zirah: nearly finished, but keep a copy of anything important.")
                                  : qsTr("This is a beta of Zirah: things may still change or break, so keep a copy of anything important.")
                            color: page.k.text
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                        }
                    }
                    Flow {
                        width: parent.width
                        spacing: 6
                        Repeater {
                            model: [["M12 7v5l3 2 M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z", qsTr("About 6 minutes")],
                                    ["M4 7h10v10H4z M10 4h10v10", qsTr("Two copies, for safe updates")],
                                    ["M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z", qsTr("Encrypted at the first start")]]
                            delegate: Rectangle {
                                required property var modelData
                                readonly property var h: Look.hero(Look.installHue)
                                width: chipRow.implicitWidth + 20; height: 24
                                radius: page.k.chipR
                                color: h.chip
                                border.width: 1; border.color: h.chipBorder
                                Row {
                                    id: chipRow
                                    anchors.centerIn: parent
                                    spacing: 6
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; path: parent.parent.modelData[0]; color: parent.parent.h.ink }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: parent.parent.modelData[1]
                                        color: parent.parent.h.ink
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // What was found, under its heading
            Column {
                width: parent.width
                spacing: 8
                Row {
                    spacing: 10
                    Text { text: qsTr("This computer"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text {
                        anchors.baseline: parent.children[0].baseline
                        text: Setup.loading ? qsTr("Looking at it now. Nothing changes on it.") : qsTr("Checked just now. Nothing has changed on it yet.")
                        color: page.k.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }

                // Zirah Doctor's check of this computer, when it was checked from the stick
                // ("Will Zirah work on this computer?", board PcCheck: door C), or the
                // way to it from Try Zirah's desktop when it wasn't
                Tile {
                    id: checkStrip
                    readonly property var c: Setup.check || ({})
                    readonly property bool found: c.found === true
                    readonly property bool before: (c.steps || []).some((s) => s === "bitlocker" || s === "windows-off" || s === "raid-ahci")
                    visible: found || !(page.host && page.host.stickMode)
                    width: parent.width
                    height: Math.max(56, stripRow.implicitHeight + 18)
                    Row {
                        id: stripRow
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 28
                        spacing: 12
                        IconBox {
                            anchors.verticalCenter: parent.verticalCenter
                            path: "M5 5h14v10H5z M3 19h18 M9 10l2 2 4-4"
                            color: Look.mono ? Look.paper : Look.dk ? Look.alpha("#14B8A6", 0.2) : Look.hue("#14B8A6").soft
                            ink: Look.hue("#14B8A6").ink
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 36 - 12 - checkBtn.width - 12 - (checkStrip.found ? tally.width + 12 : 0)
                            spacing: 2
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: checkStrip.found ? qsTr("Checked by Zirah Doctor on %1").arg(checkStrip.c.made) : qsTr("Not checked yet")
                                color: page.k.text
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            Text {   // (two lines when it needs them: the step before installing mustn't be cut short)
                                width: parent.width; wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight
                                text: !checkStrip.found ? qsTr("Five minutes from the stick shows what works here, before anything changes.")
                                    : checkStrip.before ? qsTr("%1 work, %2 after a step, %3 not yet. A step comes before installing: see the report.").arg(checkStrip.c.works).arg(checkStrip.c.step).arg(checkStrip.c.notyet)
                                    : qsTr("%1 work, %2 after a step, %3 not yet. The report goes along with Zirah.").arg(checkStrip.c.works).arg(checkStrip.c.step).arg(checkStrip.c.notyet)
                                color: checkStrip.before ? Look.tone.warn.ink : page.k.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        // One block per part, in its verdict's colour
                        Row {
                            id: tally
                            visible: checkStrip.found
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            Repeater {
                                model: checkStrip.c.verdicts || []
                                delegate: Rectangle {
                                    required property string modelData
                                    readonly property string tn: ({ works: "ok", step: "warn", notyet: "bad" })[modelData] || "info"
                                    width: 7; height: 16
                                    radius: Look.square ? 0 : 2
                                    color: Look.mono ? (tn === "ok" ? Look.ink : "transparent") : Look.tone[tn].fill
                                    border.width: Look.mono && tn !== "ok" ? 1 : 0
                                    border.color: Look.ink
                                }
                            }
                        }
                        Btn {
                            id: checkBtn
                            visible: !(page.host && page.host.stickMode)
                            anchors.verticalCenter: parent.verticalCenter
                            text: checkStrip.found ? qsTr("See the report") : qsTr("Check this computer…")
                            onClicked: Setup.openCheck()
                        }
                    }
                }

                // Two rows of three tiles; each row as tall as its tallest
                Repeater {
                    model: 2
                    delegate: Row {
                        id: tileRow
                        required property int index
                        readonly property var items: index === 0 ? page.checks.slice(0, 3)
                                                     : page.checks.length > 5 ? page.checks.slice(3, 6) : page.checks.slice(3, 5).concat([null])
                        readonly property real cell: (page.width - 20) / 3
                        readonly property real tall: {
                            let h = 138
                            for (let i = 0; i < children.length; ++i) if (children[i].wanted) h = Math.max(h, children[i].wanted)
                            return h
                        }
                        spacing: 10
                        Repeater {
                            model: tileRow.items
                            delegate: Tile {
                                id: tile
                                required property var modelData
                                readonly property bool keepUsing: modelData === null
                                readonly property var c: modelData || []
                                readonly property var hue: keepUsing ? null : Look.hue(c[0])
                                readonly property real wanted: col.implicitHeight + 24 + (bottomPart.visible ? bottomPart.height + 6 : 0)
                                width: tileRow.cell
                                height: tileRow.tall
                                dashed: keepUsing
                                Column {
                                    id: col
                                    x: 14; y: 12
                                    width: parent.width - 28
                                    spacing: 6
                                    Item {
                                        width: parent.width; height: 36
                                        IconBox {
                                            visible: !tile.keepUsing
                                            path: tile.c[1] || ""
                                            color: Look.mono ? Look.paper : Look.dk ? Look.alpha(tile.c[0] || "#000", 0.2) : (tile.hue ? tile.hue.soft : "transparent")
                                            ink: tile.hue ? tile.hue.ink : Look.ink
                                        }
                                        StickPic { visible: tile.keepUsing; size: 34; chips: false }
                                        Pill {
                                            visible: !tile.keepUsing
                                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -1
                                            kind: tile.c[4] || "none"
                                            text: tile.c[5] || ""
                                        }
                                    }
                                    Text {
                                        // From the stick's first-start screen there's no desktop to use while it
                                        // copies (Install or Try, 17 Dec 2026): the stick's part afterwards instead
                                        text: tile.keepUsing ? (page.host && page.host.stickMode ? qsTr("The stick stays as it is") : qsTr("You can keep using it")) : tile.c[2]
                                        color: page.k.text
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                    }
                                    Text {
                                        width: parent.width
                                        wrapMode: Text.Wrap
                                        lineHeight: 1.2
                                        text: tile.keepUsing ? (page.host && page.host.stickMode ? qsTr("Nothing on it changes. Keep it afterwards: it can repair Zirah on this computer.")
                                                                                              : qsTr("Zirah on the stick keeps running while it installs. Browse, write or read while you wait.")) : tile.c[3]
                                        color: page.k.muted
                                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                    }
                                }
                                // A meter, or an aside under a dashed line, at the foot
                                Item {
                                    id: bottomPart
                                    visible: !tile.keepUsing && (tile.c[6] >= 0 || tile.c[9] !== "")
                                    x: 14; width: parent.width - 28
                                    anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                                    height: tile.c[6] >= 0 ? 22 : aside.implicitHeight + 8
                                    Column {
                                        visible: tile.c[6] >= 0
                                        width: parent.width
                                        spacing: 4
                                        Rectangle {
                                            width: parent.width; height: 6
                                            radius: Look.square ? 0 : 3
                                            color: page.k.track
                                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                            clip: true
                                            Rectangle {
                                                height: parent.height
                                                width: parent.width * Math.max(0, Math.min(1, tile.c[6] || 0))
                                                radius: parent.radius
                                                color: tile.c[7] || "transparent"
                                            }
                                        }
                                        Text { text: tile.c[8] || ""; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                                    }
                                    Item {
                                        visible: tile.c[9] !== "" && tile.c[9] !== undefined
                                        anchors.fill: parent
                                        Row {
                                            width: parent.width
                                            spacing: 3
                                            Repeater {
                                                model: Math.max(0, Math.floor(parent.width / 6))
                                                delegate: Rectangle { width: 3; height: 1; color: page.k.line }
                                            }
                                        }
                                        Text {
                                            id: aside
                                            y: 7
                                            width: parent.width
                                            wrapMode: Text.Wrap
                                            text: tile.c[9] || ""
                                            color: page.k.muted
                                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // The Wi-Fi the stick is on goes to the computer too, unless unticked
    // (from Welcome on the stick, or Try Zirah's desktop: a network iwd knows)
    readonly property bool offerWifi: Setup.wifiName !== "" && (Setup.stickMode || Object.keys(Setup.carry || {}).length > 0)

    Footer {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        text: page.offerWifi && page.ready ? ""
              : page.notInstallable ? qsTr("Zirah can’t be installed from this stick: see the last tile.")
              : Setup.disksError !== "" && !page.disk ? Setup.disksError
              : !page.ready && !Setup.loading ? qsTr("Zirah can’t be installed here yet: see the tiles above.")
              : page.host && page.host.stickMode ? qsTr("Nothing is changed until you press Install on the next page.")
              : qsTr("Nothing changes on this computer until you choose where Zirah goes, next.")
        Btn {
            visible: Setup.disksError !== "" && !Setup.loading
            text: qsTr("Look again")
            onClicked: Setup.refresh()
        }
        Btn {
            visible: !!page.host && page.host.stickMode
            text: qsTr("Back")
            onClicked: page.host.backward("before")
        }
        Btn {
            text: page.host && page.host.stickMode ? qsTr("Continue") : qsTr("Start")
            kind: "primary"
            pad: 26
            enabled: page.ready
            onClicked: page.host.forward("before")
        }
    }
    // Bring the Wi-Fi “Home” with you: a tick box where the foot's words go
    Item {
        visible: page.offerWifi && page.ready
        x: 0; y: foot.y + 15
        width: wifiRow.implicitWidth; height: 32
        Row {
            id: wifiRow
            anchors.verticalCenter: parent.verticalCenter
            spacing: 9
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 18; height: 18
                radius: Look.square ? 0 : 5
                color: Setup.bringWifi ? (Look.mono ? Look.ink : page.k.accFill) : "transparent"
                border.width: Setup.bringWifi && !Look.mono ? 0 : 1.5
                border.color: Look.mono ? Look.ink : page.k.muted
                PathIcon { visible: Setup.bringWifi; anchors.centerIn: parent; size: 12; lineWidth: 3; path: "M5 12.5l4.5 4.5L19 7.5"; color: Look.mono ? Look.paper : "#FFFFFF" }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Bring the Wi-Fi “%1” with you").arg(Setup.wifiName)
                color: page.k.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
            }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Setup.bringWifi = !Setup.bringWifi }
        Accessible.role: Accessible.CheckBox
        Accessible.name: qsTr("Bring the Wi-Fi “%1” with you").arg(Setup.wifiName)
        Accessible.checked: Setup.bringWifi
    }
}
