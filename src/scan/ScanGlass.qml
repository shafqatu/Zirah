import QtQuick
import Zirah.Ui
import Zirah.Scan
import "Icons.js" as Icons

// The glass (the board's "On the glass"): the scanner's quick look, with the
// page it found outlined and four corners to drag, so only part of the glass
// is scanned (Whole glass puts them back); several photos or receipts each
// outlined and numbered; beside it what was found, Turn and Look again.
// The picture is the glass as it lies, so it isn't turned round in
// right-to-left languages.
Rectangle {
    id: view
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var scan: win.scan
    readonly property bool busy: Scanner.state !== "" || ScanSession.busy !== ""
    readonly property color ink: c.mono ? "#FFFFFF" : t.style === "glass" && t.dark ? "#93C5FD" : "#60A5FA"
    readonly property real ratio: Scanner.options.width && Scanner.options.height ? Scanner.options.width / Scanner.options.height : 0.727

    // The corners shown: dragged ones, else the paper's (found, A4 or Letter from the corner, or all of it)
    readonly property var shown: {
        if (scan.corners) return scan.corners
        let w = 1, h = 1
        if (scan.paper === "find" && Scanner.paper.corners) return Scanner.paper.corners
        if ((scan.paper === "a4" || scan.paper === "letter") && Scanner.options.width && Scanner.options.height) {
            w = Math.min(1, (scan.paper === "a4" ? 210 : 215.9) / Scanner.options.width)
            h = Math.min(1, (scan.paper === "a4" ? 297 : 279.4) / Scanner.options.height)
        }
        return [{ x: 0, y: 0 }, { x: w, y: 0 }, { x: w, y: h }, { x: 0, y: h }]
    }
    readonly property bool dragged: scan.corners !== null
    readonly property bool canDrag: Scanner.preview !== "" && !scan.separate && !busy

    function moveCorner(i, fx, fy) {
        const k = shown.map((p) => ({ x: p.x, y: p.y }))
        k[i] = { x: Math.max(0, Math.min(1, fx)), y: Math.max(0, Math.min(1, fy)) }
        scan.corners = k
    }

    Item {
        id: lying
        anchors.fill: parent

        Rectangle {
            id: glass
            // The glass as the scanner sees it, in every language: its picture, the
            // outline and the corners aren't turned round (language/turner.h)
            property bool upright: true
            readonly property real maxW: parent.width - side.width - 56
            readonly property real maxH: parent.height - 40
            width: Math.max(80, Math.min(maxW, maxH * view.ratio))
            height: width / view.ratio
            x: Math.max(20, (parent.width - side.width - 20 - width) / 2)
            anchors.verticalCenter: parent.verticalCenter
            radius: view.c.mono ? 0 : 8
            gradient: Gradient {
                GradientStop { position: 0; color: view.c.mono ? "#000000" : "#2B3443" }
                GradientStop { position: 1; color: view.c.mono ? "#000000" : "#141A22" }
            }
            border.width: 1
            border.color: view.c.mono ? "#000000" : Qt.rgba(0, 0, 0, 0.55)
            Image {
                anchors.fill: parent
                anchors.margins: 1
                source: Scanner.preview
                fillMode: Image.Stretch
                asynchronous: true
                cache: false
            }
            // The scanner's light, moving down the glass while it looks
            Rectangle {
                visible: Scanner.state === "previewing" || (Scanner.state === "scanning" && view.scan.source === "glass")
                width: parent.width; height: 3
                color: "#FBBF24"
                opacity: 0.9
                SequentialAnimation on y {
                    running: parent.visible && !Theme.reduceMotion
                    loops: Animation.Infinite
                    NumberAnimation { from: 6; to: glass.height - 9; duration: 2600; easing.type: Easing.InOutSine }
                    NumberAnimation { from: glass.height - 9; to: 6; duration: 2600; easing.type: Easing.InOutSine }
                }
            }
            // Separate items: each outlined and numbered
            Repeater {
                model: view.scan.separate ? Scanner.items : []
                Item {
                    required property var modelData
                    required property int index
                    anchors.fill: parent
                    Canvas {
                        anchors.fill: parent
                        onPaint: {
                            const g = getContext("2d")
                            g.reset()
                            const k = modelData.corners
                            if (!k || k.length < 4) return
                            g.strokeStyle = view.ink
                            g.lineWidth = 2
                            if (view.c.mono) g.setLineDash([6, 4])
                            g.beginPath()
                            g.moveTo(k[0].x * width, k[0].y * height)
                            for (let i = 1; i < 4; ++i) g.lineTo(k[i].x * width, k[i].y * height)
                            g.closePath()
                            g.stroke()
                        }
                        Component.onCompleted: requestPaint()
                        onWidthChanged: requestPaint()
                    }
                    Rectangle {
                        x: modelData.corners[0].x * parent.width - 11; y: modelData.corners[0].y * parent.height - 11
                        width: 22; height: 22; radius: 11
                        color: view.c.mono ? "#FFFFFF" : view.c.accent
                        border.width: 2; border.color: view.c.mono ? "#000000" : "#FFFFFF"
                        Text { anchors.centerIn: parent; text: index + 1; color: view.c.mono ? "#000000" : "#FFFFFF"; font.pixelSize: 12; font.weight: Font.Bold }
                    }
                }
            }
            // The page (or the part of the glass) that's scanned, with its four corners
            Canvas {
                id: outline
                anchors.fill: parent
                visible: Scanner.preview !== "" && !view.scan.separate
                readonly property var k: view.shown
                onKChanged: requestPaint()
                onWidthChanged: requestPaint()
                onPaint: {
                    const g = getContext("2d")
                    g.reset()
                    if (!k || k.length < 4) return
                    // Outside it, dimmed
                    g.fillStyle = "rgba(0, 0, 0, 0.35)"
                    g.beginPath()
                    g.rect(0, 0, width, height)
                    g.moveTo(k[0].x * width, k[0].y * height)
                    for (let i = 3; i >= 1; --i) g.lineTo(k[i].x * width, k[i].y * height)
                    g.closePath()
                    g.fill()
                    g.strokeStyle = view.ink
                    g.lineWidth = 2
                    if (view.c.mono) g.setLineDash([6, 4])
                    g.beginPath()
                    g.moveTo(k[0].x * width, k[0].y * height)
                    for (let i = 1; i < 4; ++i) g.lineTo(k[i].x * width, k[i].y * height)
                    g.closePath()
                    g.stroke()
                }
            }
            Repeater {
                model: 4
                Rectangle {
                    id: handle
                    required property int index
                    visible: view.canDrag
                    readonly property var p: view.shown[index] || ({ x: 0, y: 0 })
                    x: p.x * glass.width - 8; y: p.y * glass.height - 8
                    width: 16; height: 16; radius: view.c.mono ? 0 : 8
                    color: drag.pressed ? view.ink : "#FFFFFF"
                    border.width: 2.5; border.color: view.c.mono ? "#000000" : view.c.accent
                    Accessible.role: Accessible.Grip
                    Accessible.name: [qsTr("Top-left corner"), qsTr("Top-right corner"), qsTr("Bottom-right corner"), qsTr("Bottom-left corner")][index]
                    HoverHandler { id: handleHover }
                    HoverTip { target: handle; hovered: handleHover.hovered && !drag.pressed; text: handle.Accessible.name }
                    MouseArea {
                        id: drag
                        anchors.fill: parent; anchors.margins: -8
                        cursorShape: Qt.SizeAllCursor
                        onPositionChanged: (m) => {
                            if (!pressed) return
                            const q = mapToItem(glass, m.x, m.y)
                            view.moveCorner(handle.index, q.x / glass.width, q.y / glass.height)
                        }
                    }
                }
            }
            Column {
                visible: Scanner.preview === ""
                anchors.centerIn: parent
                width: parent.width - 40
                spacing: 12
                IconTile {
                    visible: Scanner.device === "" && Scanner.state !== "listing" && Scanner.state !== "previewing"
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 56; path: Icons.glass; fg: "#475569"; bg: "#E2E8F0"
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: Scanner.state === "previewing" ? qsTr("Taking a quick look at the glass…")
                        : Scanner.state === "listing" ? qsTr("Looking for scanners…")
                        : Scanner.device === "" ? qsTr("No scanner yet. Turn it on, or pick Phone to scan with a phone.")
                        : qsTr("Put a page face down on the glass, against the corner.")
                    color: "#E2E8F0"; font.family: view.t.font; font.pixelSize: Theme.fs(13)
                }
            }
        }
    }

    // What was found, the corners, Turn and Look again
    Column {
        id: side
        anchors.right: parent.right; anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        width: 178
        spacing: 10
        Card {
            width: parent.width
            padding: 12
            visible: Scanner.preview !== ""
            Column {
                width: parent.width
                spacing: 6
                Row {
                    spacing: 6
                    PathIcon { size: 15; lineWidth: Icons.stroke(size); path: Icons.corners; color: view.c.ok; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        text: view.scan.separate ? (Scanner.items.length > 0 ? (Scanner.items.length === 1 ? qsTr("Found 1 thing") : qsTr("Found %1 things").arg(Scanner.items.length)) : qsTr("Nothing separate found"))
                            : view.dragged ? qsTr("Your corners") : (view.scan.paper === "find" && Scanner.paper.corners ? qsTr("Found the page") : qsTr("The whole glass"))
                        color: view.c.ok; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: view.scan.separate ? qsTr("Each one is cropped and turned straight by itself.")
                        : view.dragged ? qsTr("Only what’s inside them is scanned, turned square.")
                        : (view.scan.paper === "find" && Scanner.paper.corners
                           ? qsTr("%1 × %2 mm, turned %3° straight").arg(Math.round(Scanner.paper.w)).arg(Math.round(Scanner.paper.h)).arg(Math.abs(Scanner.paper.degrees).toFixed(1))
                           : view.scan.paper === "find" ? qsTr("The page can’t be told apart from the lid, so the whole glass is scanned and straightened.")
                           : qsTr("Scanned as it is, from the corner."))
                    color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
        Card {
            width: parent.width
            padding: 12
            visible: Scanner.preview !== "" && !view.scan.separate
            Column {
                width: parent.width
                spacing: 8
                // A small picture: a corner dragged in
                Canvas {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 118; height: 62
                    onPaint: {
                        const g = getContext("2d")
                        g.reset()
                        const mono = view.c.mono
                        g.fillStyle = mono ? "#000000" : "#1E2733"
                        g.fillRect(0, 0, width, height)
                        g.fillStyle = "#FFFFFF"
                        g.fillRect(12, 10, 58, 38)
                        g.strokeStyle = mono ? "#FFFFFF" : "#60A5FA"
                        g.lineWidth = 2
                        g.strokeRect(12, 10, 46, 30)
                        g.fillStyle = "#FFFFFF"
                        g.strokeRect(9, 7, 6, 6)
                        g.strokeRect(55, 37, 6, 6)
                        g.beginPath(); g.moveTo(64, 41); g.lineTo(86, 26); g.stroke()
                        g.beginPath(); g.moveTo(64, 41); g.lineTo(70, 40); g.moveTo(64, 41); g.lineTo(65, 35); g.stroke()
                        g.fillStyle = "#FFFFFF"
                        g.beginPath(); g.moveTo(90, 18); g.lineTo(90, 34); g.lineTo(94, 30); g.lineTo(97, 36); g.lineTo(99, 35); g.lineTo(96, 29); g.lineTo(101, 29); g.closePath(); g.fill()
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: qsTr("Drag the corners to scan part of the glass")
                    color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
                PushButton {
                    width: parent.width
                    icon: Icons.corners
                    text: qsTr("Whole glass")
                    enabled: !view.busy && (view.dragged || view.scan.paper !== "glass")
                    property string command: "wholeGlass"
                    onClicked: view.win.run(command)
                }
            }
        }
        PushButton {
            property bool upright: true      // (a quarter turn to the right, in every language)
            width: parent.width
            icon: Icons.rotate
            text: qsTr("Turn")
            enabled: ScanSession.count > 0 && ScanSession.busy === ""
            property string command: "turnRight"
            onClicked: view.win.run(command)
        }
        PushButton {
            width: parent.width
            icon: Icons.eye
            text: qsTr("Look again")
            enabled: !view.busy && Scanner.device !== ""
            property string command: "lookAgain"
            onClicked: view.win.run(command)
        }
    }
}
