import QtQuick
import Zirah.Ui
import Zirah.Reader
import "Icons.js" as Icons

// The scan view's right panel, where the inspector usually is: the scanner's
// settings as pictures (where the pages come from, colours, detail, paper),
// then, once the pages are in, where they go: a new PDF, or into the one
// that's open, before, after or in place of a page.
Flickable {
    id: set
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var scan: win.scan
    readonly property var doc: win.pane && win.pane.isPdf && win.pane.ready ? win.pane.doc : null
    contentHeight: col.implicitHeight + 28
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    component Heading: Text {
        color: set.c.muted; font.family: set.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
    }
    component SwitchRow: Item {
        id: sr
        property string label: ""
        property string note: ""
        property bool checked: false
        property bool enabled: true
        signal toggled(bool on)
        width: parent ? parent.width : 0
        height: Math.max(36, texts.implicitHeight + 10)
        opacity: enabled ? 1 : 0.5
        Column {
            id: texts
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - sw.width - 10
            Text { width: parent.width; wrapMode: Text.Wrap; text: sr.label; color: set.c.text; font.family: set.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; visible: sr.note !== ""; text: sr.note; color: set.c.muted; font.family: set.t.font; font.pixelSize: Theme.fs(11) }
        }
        Toggle {
            id: sw
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            checked: sr.checked
            enabled: sr.enabled
            name: sr.label
            onToggled: (on) => sr.toggled(on)
        }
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

    Column {
        id: col
        x: 14; y: 14
        width: set.width - 28
        spacing: 14

        // ---- scanning -------------------------------------------------------------------
        Column {
            visible: set.scan.stage === "glass" || set.scan.stage === "feeder" || set.scan.stage === "phone"
            width: parent.width
            spacing: 14
            Column {
                width: parent.width
                spacing: 8
                Heading { text: qsTr("Pages from") }
                Grid {
                    width: parent.width
                    columns: set.win.phoneAvailable ? 4 : 3
                    spacing: 6
                    Repeater {
                        model: [{ id: "glass", label: qsTr("Glass"), d: Icons.glass, ok: Scanner.options.glass !== false },
                                { id: "feeder", label: qsTr("Feeder"), d: Icons.feeder, ok: Scanner.options.feeder === true },
                                { id: "both", label: qsTr("Both sides"), d: Icons.both, ok: Scanner.options.duplex === true },
                                { id: "phone", label: qsTr("Phone"), d: Icons.phone, ok: set.win.phoneAvailable }].filter((s) => s.id !== "phone" || set.win.phoneAvailable)
                        ScanTile {
                            required property var modelData
                            width: (col.width - 6 * (set.win.phoneAvailable ? 3 : 2)) / (set.win.phoneAvailable ? 4 : 3)
                            label: modelData.label
                            on: set.scan.source === modelData.id
                            enabled: modelData.ok || modelData.id === "glass"
                            onClicked: set.win.pickSource(modelData.id)
                            PathIcon { size: 22; lineWidth: 1.7; path: modelData.d; color: parent.on && !set.c.mono ? set.c.accent : set.c.text }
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
                        PathIcon { size: 18; lineWidth: 1.9; path: Icons.phone; color: set.c.text }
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
                            PathIcon { size: 15; lineWidth: 2; path: modelData.d; color: set.c.muted }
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
                        PushButton { text: qsTr("New code"); onClicked: { set.win.phone.stop(); set.win.phone.start() } }
                        PushButton { text: qsTr("Stop"); danger: true; onClicked: set.win.pickSource("glass") }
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
            Column {
                visible: set.scan.source !== "phone"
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
                visible: set.scan.source !== "phone"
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
                visible: set.scan.source === "glass"
                width: parent.width
                spacing: 8
                Heading { text: qsTr("Paper") }
                Segmented {
                    width: parent.width
                    options: [{ value: "find", label: qsTr("Find it") }, { value: "a4", label: "A4" }, { value: "letter", label: qsTr("Letter") }, { value: "glass", label: qsTr("All") }]
                    current: set.scan.paper
                    enabled: !set.scan.separate
                    onPicked: (v) => set.scan.paper = v
                }
            }
            Rectangle { visible: set.scan.source !== "phone"; width: parent.width; height: 1; color: set.c.divider }
            SwitchRow {
                visible: set.scan.source === "glass"
                label: qsTr("Separate items")
                note: qsTr("Several photos or receipts at once")
                checked: set.scan.separate
                onToggled: (on) => set.scan.separate = on
            }
            SwitchRow {
                visible: set.scan.source === "both"
                label: qsTr("Leave out blank backs")
                note: qsTr("Backs with nothing on them")
                checked: set.scan.skipBlank
                onToggled: (on) => set.scan.skipBlank = on
            }
            SwitchRow {
                label: qsTr("Searchable text")
                note: ScanSession.canRead ? qsTr("English · read on this computer") : qsTr("Tesseract’s English isn’t installed")
                checked: ScanSession.searchable && ScanSession.canRead
                enabled: ScanSession.canRead
                onToggled: (on) => ScanSession.searchable = on
            }
        }

        // ---- where the pages go ----------------------------------------------------------
        Column {
            visible: set.scan.stage === "table"
            width: parent.width
            spacing: 12
            Text {
                text: qsTr("Save %1").arg(set.win.pagesText(ScanSession.count))
                color: set.c.text; font.family: set.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Row {
                spacing: 8
                ScanTile {
                    width: (col.width - 8) / 2
                    label: qsTr("A new PDF")
                    on: set.scan.dest === "new"
                    onClicked: set.scan.dest = "new"
                    PathIcon { size: 26; lineWidth: 1.6; path: Icons.plus; color: parent.on && !set.c.mono ? set.c.accent : set.c.text }
                }
                ScanTile {
                    width: (col.width - 8) / 2
                    label: set.doc ? qsTr("Into %1").arg(set.win.pane.title) : qsTr("Into a PDF (open one first)")
                    on: set.scan.dest === "into"
                    enabled: set.doc !== null
                    onClicked: set.scan.dest = "into"
                    PathIcon { size: 26; lineWidth: 1.6; path: Icons.insert; color: parent.on && !set.c.mono ? set.c.accent : set.c.text }
                }
            }
            Column {
                visible: set.scan.dest === "new"
                width: parent.width
                spacing: 6
                Heading { text: qsTr("Name") }
                Field {
                    id: nameField
                    width: parent.width
                    text: set.scan.name
                    name: qsTr("Name")
                    onEdited: set.scan.name = text
                }
                Text {
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: qsTr("In %1").arg(PdfApp.displayPath(set.scan.folder))
                    color: set.c.muted; font.family: set.t.font; font.pixelSize: Theme.fs(11)
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: set.win.pickScanFolder() }
                }
            }
            Rectangle { width: parent.width; height: 1; color: set.c.divider }
            SwitchRow {
                label: qsTr("Searchable text")
                note: ScanSession.canRead ? qsTr("English · read on this computer") : qsTr("Tesseract’s English isn’t installed")
                checked: ScanSession.searchable && ScanSession.canRead
                enabled: ScanSession.canRead
                onToggled: (on) => ScanSession.searchable = on
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("Pages you haven’t saved stay here while Zirah Reader is open; closing it asks first.")
                color: set.c.muted; font.family: set.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Column {
            visible: set.scan.stage === "into"
            width: parent.width
            spacing: 10
            Text {
                text: qsTr("Where they go")
                color: set.c.text; font.family: set.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Repeater {
                model: [{ id: "after", label: qsTr("After page") }, { id: "before", label: qsTr("Before page") }, { id: "instead", label: qsTr("In place of page") }]
                Rectangle {
                    required property var modelData
                    readonly property bool on: set.scan.where === modelData.id
                    width: col.width; height: 40; radius: set.c.radius
                    color: on ? (set.c.mono ? "#FFFFFF" : Qt.rgba(set.c.accent.r, set.c.accent.g, set.c.accent.b, 0.12)) : set.c.card
                    border.width: on ? (set.c.mono ? 3 : 2) : 1; border.color: on ? set.c.accent : set.c.divider
                    Accessible.role: Accessible.RadioButton; Accessible.name: modelData.label; Accessible.checked: on
                    Rectangle {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: 16; height: 16; radius: 8
                        color: parent.on ? "#FFFFFF" : "transparent"
                        border.width: parent.on ? 5 : 1.5; border.color: parent.on ? set.c.accent : set.c.muted
                    }
                    Text { x: 34; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: set.c.text; font.family: set.t.font; font.pixelSize: Theme.fs(13) }
                    Row {
                        anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        PushButton { text: "−"; padding: 8; enabled: parent.parent.on && set.scan.wherePage > 1; onClicked: set.scan.wherePage-- }
                        Text { width: 26; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignHCenter; text: set.scan.where === modelData.id ? set.scan.wherePage : "–"; color: set.c.text; font.family: set.t.font; font.pixelSize: Theme.fs(13) }
                        PushButton { text: "+"; padding: 8; enabled: parent.parent.on && set.doc && set.scan.wherePage < set.doc.pageCount; onClicked: set.scan.wherePage++ }
                    }
                    MouseArea { anchors.fill: parent; z: -1; onClicked: set.scan.where = modelData.id }
                }
            }
            Rectangle {
                width: parent.width; height: 70
                radius: set.c.radius; color: set.c.card; border.width: 1; border.color: set.c.cardBorder
                Row {
                    anchors.centerIn: parent
                    spacing: 18
                    Column {
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: set.doc ? set.doc.pageCount : 0; color: set.c.text; font.family: set.t.font; font.pixelSize: 24; font.weight: Font.DemiBold }
                        Text { text: qsTr("pages now"); color: set.c.muted; font.family: set.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 20; path: Icons.rightArrow; color: set.c.muted }
                    Column {
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: set.doc ? set.doc.pageCount + ScanSession.count - (set.scan.where === "instead" ? 1 : 0) : 0
                            color: set.c.accent; font.family: set.t.font; font.pixelSize: 24; font.weight: Font.DemiBold
                        }
                        Text { text: qsTr("after"); color: set.c.muted; font.family: set.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
            Text {
                visible: set.doc !== null && set.doc.signedDigitally
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("This PDF is signed. Adding pages means the signature no longer covers the whole file.")
                color: set.t.danger; font.family: set.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
}
