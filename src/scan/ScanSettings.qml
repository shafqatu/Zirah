import QtQuick
import Zirah.Ui
import Zirah.Scan
import "Icons.js" as Icons

// Zirah Scan's right panel: where the pages come from and how they're
// scanned, as pictures (sources, colours, detail, paper, separate items,
// blank backs), and at its foot how they're saved (ScanSaveAs) or, when
// Zirah Reader asked, where in its PDF they go (ScanWhere). For Zirah Reader
// the settings fold into one line ("Colour · 300 dpi · Find it"), so the
// place in its PDF has the room.
Item {
    id: set
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var scan: win.scan
    readonly property bool folded: win.readerMode && !scan.allSettings

    component Heading: Text {
        color: set.c.muted; font.family: set.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
    }
    // A little landscape, in colour, grey or black and white
    component Landscape: Canvas {
        property string kind: "colour"
        width: 62; height: 38
        onKindChanged: requestPaint()
        onPaint: {
            const g = getContext("2d")
            const p = set.c.mono || kind === "bw" ? { sky: "#FFFFFF", sun: "#FFFFFF", a: "#000000", b: "#000000", line: "#000000" }
                    : kind === "grey" ? { sky: "#D1D5DB", sun: "#F3F4F6", a: "#6B7280", b: "#4B5563", line: "transparent" }
                    : { sky: "#7DD3FC", sun: "#FDE047", a: "#22C55E", b: "#15803D", line: "transparent" }
            g.fillStyle = p.sky; g.fillRect(0, 0, width, height)
            g.fillStyle = p.sun; g.strokeStyle = p.line; g.beginPath(); g.arc(46, 10, 6, 0, 2 * Math.PI); g.fill(); g.stroke()
            g.fillStyle = p.a; g.beginPath(); g.moveTo(0, 27); g.quadraticCurveTo(15, 13, 29, 25); g.quadraticCurveTo(45, 33, 62, 21); g.lineTo(62, 38); g.lineTo(0, 38); g.fill()
            g.fillStyle = p.b; g.beginPath(); g.moveTo(0, 32); g.quadraticCurveTo(20, 22, 39, 30); g.quadraticCurveTo(52, 34, 62, 28); g.lineTo(62, 38); g.lineTo(0, 38); g.fill()
        }
    }

    Flickable {
        id: flick
        anchors.top: parent.top
        anchors.bottom: foot.top
        width: parent.width
        contentHeight: col.implicitHeight + 28
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 14; y: 14
            width: set.width - 28
            spacing: 14

            Column {
                width: parent.width
                spacing: 8
                Heading { text: qsTr("Pages from") }
                Grid {
                    width: parent.width
                    columns: 4
                    spacing: 6
                    Repeater {
                        model: [{ id: "glass", label: qsTr("Glass"), d: Icons.glass, ok: Scanner.options.glass !== false },
                                { id: "feeder", label: qsTr("Feeder"), d: Icons.feeder, ok: Scanner.options.feeder === true },
                                { id: "both", label: qsTr("Both sides"), d: Icons.both, ok: Scanner.options.duplex === true },
                                { id: "phone", label: qsTr("Phone"), d: Icons.phoneCam, ok: true }]
                        ScanTile {
                            required property var modelData
                            width: (col.width - 18) / 4
                            label: modelData.label
                            on: set.scan.source === modelData.id
                            enabled: (modelData.ok || modelData.id === "glass") && set.scan.stage !== "saved"
                            onClicked: set.win.run("source:" + modelData.id)
                            PathIcon { size: 22; lineWidth: Icons.stroke(size); path: modelData.d; color: parent.on && !set.c.mono ? set.c.accent : set.c.text }
                        }
                    }
                }
            }

            // The phone: where it is, what keeps it safe, how long the door stays open
            Rectangle {
                visible: set.scan.source === "phone"
                width: parent.width
                height: phoneCol.implicitHeight + 24
                radius: set.c.radius
                color: set.c.card
                border.width: 1; border.color: set.c.cardBorder
                Column {
                    id: phoneCol
                    x: 12; y: 12
                    width: parent.width - 24
                    spacing: 8
                    Row {
                        spacing: 8
                        PathIcon { size: 18; lineWidth: Icons.stroke(size); path: Icons.phone; color: set.c.text }
                        Text {
                            text: set.win.phone.joinedName !== "" ? set.win.phone.joinedName : qsTr("Your phone")
                            color: set.c.text; font.family: set.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                        Chip {
                            text: set.win.phone.state === "untrusted" ? qsTr("Off here") : set.win.phone.state === "error" ? qsTr("Not open")
                                : set.win.phone.joinedName !== "" ? qsTr("Joined") : qsTr("Waiting")
                            kind: set.win.phone.state === "untrusted" || set.win.phone.state === "error" ? "warn" : set.win.phone.joinedName !== "" ? "ok" : "info"
                        }
                    }
                    Repeater {
                        model: set.win.phone.state === "untrusted"
                               ? [{ d: Icons.wifi, title: set.win.phone.network || qsTr("This network"), sub: qsTr("Not a network you trust") },
                                  { d: Icons.finalize, title: qsTr("Nothing is opened"), sub: qsTr("No phone can reach this computer here") }]
                               : [{ d: Icons.wifi, title: set.win.phone.network || qsTr("Looking…"), sub: qsTr("A network you trust") },
                                  { d: Icons.lock, title: qsTr("A one-time key"), sub: qsTr("Pages are locked on the phone before they leave it") },
                                  { d: Icons.clock, title: set.win.phone.state === "open" ? qsTr("Open for %1 more").arg(Math.floor(set.win.phone.secondsLeft / 60) + ":" + String(set.win.phone.secondsLeft % 60).padStart(2, "0")) : qsTr("Not open"),
                                    sub: set.win.phone.state === "open" ? qsTr("Each page sent adds time") : (set.win.phone.errorText || qsTr("Starting…")) }]
                        Row {
                            required property var modelData
                            spacing: 8
                            PathIcon { size: 15; lineWidth: Icons.stroke(size); path: modelData.d; color: set.c.muted }
                            Column {
                                width: phoneCol.width - 24
                                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.title; color: set.c.text; font.family: set.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.sub; color: set.c.muted; font.family: set.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                    Row {
                        spacing: 8
                        visible: set.win.phone.state !== "untrusted"
                        PushButton { property string command: "newPhoneCode"; text: qsTr("New code"); onClicked: set.win.run(command) }
                        PushButton { property string command: "stopPhone"; text: qsTr("Stop"); danger: true; onClicked: set.win.run(command) }
                    }
                }
            }
            Text {
                visible: set.scan.source === "phone"
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("The phone needs to be on the same Wi-Fi as this computer. Any phone with a camera and a browser works.")
                color: set.c.muted; font.family: set.t.font; font.pixelSize: Theme.fs(12)
            }

            // For Zirah Reader: the settings in one line, opened when wanted
            Dropdown {
                visible: set.win.readerMode && set.scan.source !== "phone"
                width: parent.width
                text: set.win.coloursName(set.scan.colours) + " · " + qsTr("%1 dpi").arg(set.scan.dpi)
                      + (set.scan.source === "glass" ? " · " + set.win.paperName(set.scan.paper) : "")
                onClicked: set.scan.allSettings = !set.scan.allSettings
                Accessible.name: qsTr("Scan settings")
            }

            Column {
                visible: set.scan.source !== "phone" && !set.folded
                width: parent.width
                spacing: 8
                Heading { text: qsTr("Colours") }
                Row {
                    spacing: 6
                    Repeater {
                        model: [{ id: "colour", label: qsTr("Colour") }, { id: "grey", label: qsTr("Grey") }, { id: "bw", label: qsTr("Black & white") }]
                        ScanTile {
                            required property var modelData
                            width: (col.width - 12) / 3
                            label: modelData.label
                            on: set.scan.colours === modelData.id
                            onClicked: set.scan.colours = modelData.id
                            Landscape { kind: modelData.id }
                        }
                    }
                }
            }
            Column {
                visible: set.scan.source !== "phone" && !set.folded
                width: parent.width
                spacing: 8
                Heading { text: qsTr("Detail") }
                Row {
                    spacing: 6
                    Repeater {
                        model: {
                            const d = Scanner.options.dpis || [150, 300, 600]
                            const names = [qsTr("Text"), qsTr("Documents"), qsTr("Photos")]
                            return d.map((v, i) => ({ dpi: v, label: names[Math.min(i, 2)], soft: [12, 20, 0][Math.min(i, 2)] }))
                        }
                        ScanTile {
                            required property var modelData
                            width: (col.width - 12) / 3
                            label: modelData.label
                            sub: qsTr("%1 dpi").arg(modelData.dpi)
                            on: set.scan.dpi === modelData.dpi
                            onClicked: set.scan.dpi = modelData.dpi
                            // Softer at lower detail: the letters drawn small and enlarged
                            Text {
                                text: "Aa"
                                color: set.c.text
                                font.family: "DejaVu Serif"; font.pixelSize: 22
                                layer.enabled: modelData.soft > 0
                                layer.textureSize: Qt.size(modelData.soft * 1.6, modelData.soft)
                                layer.smooth: true
                            }
                        }
                    }
                }
            }
            Column {
                visible: set.scan.source === "glass" && !set.folded
                width: parent.width
                spacing: 8
                Heading { text: qsTr("Paper") }
                Segmented {
                    width: parent.width
                    options: [{ value: "find", label: qsTr("Find it") }, { value: "a4", label: "A4" }, { value: "letter", label: qsTr("Letter") }, { value: "glass", label: qsTr("All") }]
                    current: set.scan.paper
                    enabled: !set.scan.separate
                    onPicked: (v) => { set.scan.paper = v; set.scan.corners = null }
                }
            }
            // Separate items and blank backs, as pictures that are switched on and off
            Row {
                visible: set.scan.source !== "phone" && !set.folded
                spacing: 6
                ScanTile {
                    width: (col.width - 6) / 2
                    checkable: true
                    label: qsTr("Separate items")
                    on: set.scan.separate && set.scan.source === "glass"
                    enabled: set.scan.source === "glass"
                    onClicked: { set.scan.separate = !set.scan.separate; set.scan.corners = null }
                    Canvas {
                        width: 62; height: 38
                        onPaint: {
                            const g = getContext("2d")
                            g.reset()
                            const mono = set.c.mono
                            g.fillStyle = mono ? "#FFFFFF" : "#E5E7EB"; g.fillRect(0, 0, width, height)
                            const photo = (x, y, w, h, deg, sky) => {
                                g.save(); g.translate(x, y); g.rotate(deg * Math.PI / 180)
                                g.fillStyle = mono ? "#FFFFFF" : sky; g.fillRect(-w / 2, -h / 2, w, h)
                                g.fillStyle = mono ? "#000000" : "#15803D"; g.fillRect(-w / 2, 0, w, h / 2)
                                g.strokeStyle = mono ? "#000000" : "#FFFFFF"; g.lineWidth = 1.5; g.strokeRect(-w / 2, -h / 2, w, h)
                                g.restore()
                            }
                            photo(18, 14, 24, 17, -8, "#38BDF8")
                            photo(43, 25, 24, 17, 6, "#F97316")
                        }
                    }
                }
                ScanTile {
                    width: (col.width - 6) / 2
                    checkable: true
                    label: qsTr("Leave out blank backs")
                    on: set.scan.skipBlank && (set.scan.source === "both" || set.scan.source === "feeder")
                    enabled: set.scan.source === "both" || set.scan.source === "feeder"
                    onClicked: set.scan.skipBlank = !set.scan.skipBlank
                    Canvas {
                        width: 62; height: 38
                        onPaint: {
                            const g = getContext("2d")
                            g.reset()
                            const mono = set.c.mono
                            // A written page, and a blank one crossed out behind it
                            g.strokeStyle = mono ? "#000000" : "#94A3B8"; g.lineWidth = 1.2
                            g.setLineDash([3, 2]); g.strokeRect(30, 3, 22, 30); g.setLineDash([])
                            g.beginPath(); g.moveTo(34, 8); g.lineTo(48, 28); g.moveTo(48, 8); g.lineTo(34, 28); g.stroke()
                            g.fillStyle = "#FFFFFF"; g.fillRect(10, 6, 22, 30)
                            g.strokeStyle = mono ? "#000000" : "#CBD5E1"; g.strokeRect(10, 6, 22, 30)
                            g.fillStyle = mono ? "#000000" : "#475569"
                            for (let i = 0; i < 5; ++i) g.fillRect(13, 11 + i * 5, i === 4 ? 9 : 16, 1.6)
                        }
                    }
                }
            }
        }
    }

    // ---- how they're saved, or where they go -----------------------------------------------------------
    Item {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        height: (set.win.readerMode ? where.implicitHeight : saveAs.implicitHeight) + 14
        Rectangle { width: parent.width; height: 1; color: set.c.divider }
        ScanSaveAs {
            id: saveAs
            visible: !set.win.readerMode
            win: set.win
            x: 14; y: 12
            width: parent.width - 28
        }
        ScanWhere {
            id: where
            visible: set.win.readerMode
            win: set.win
            x: 14; y: 12
            width: parent.width - 28
        }
    }
}
