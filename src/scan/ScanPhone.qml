import QtQuick
import Zirah.Ui
import Zirah.Scan
import "Icons.js" as Icons

// Scanning with a phone (the board "Zirah Scan", Phone):
//   the code for the phone's camera, then pages arriving; a page from the
//   phone picked on the left shows its photo with the page's corners, to drag
//   if Zirah misjudged one (with a magnifier), and how the page looks;
//   on a network the person hasn't marked trusted, no code: a card says why.
Item {
    id: ph
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var phone: win.phone
    // Read again whenever a page is made again (corners or look changed)
    // (working and count read for real, so the compiled binding follows both)
    readonly property var info: ScanSession.working >= 0 && win.scan.picked >= 0 && ScanSession.count > win.scan.picked ? ScanSession.phoneInfo(win.scan.picked) : ({})
    readonly property bool fixing: info.photo !== undefined

    function mmss(s) { return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0") }

    // ---- the code -------------------------------------------------------------------------
    Rectangle {
        visible: !ph.fixing && ph.phone.state !== "untrusted"
        anchors.centerIn: parent
        width: Math.min(500, parent.width - 40)
        height: 240
        radius: ph.c.mono ? 0 : 14
        color: ph.c.card
        border.width: 1; border.color: ph.c.cardBorder
        Rectangle {
            id: codeBox
            x: 22; anchors.verticalCenter: parent.verticalCenter
            width: 196; height: 196
            color: "#FFFFFF"
            border.width: ph.c.mono ? 2 : 1; border.color: ph.c.mono ? "#000000" : Qt.rgba(0.06, 0.09, 0.16, 0.1)
            Image {
                anchors.fill: parent; anchors.margins: 6
                source: ph.phone.qrSource
                smooth: false
                fillMode: Image.PreserveAspectFit
                Accessible.name: qsTr("Code for the phone")
            }
            Column {
                visible: ph.phone.state !== "open"
                anchors.centerIn: parent
                spacing: 10
                IconTile { anchors.horizontalCenter: parent.horizontalCenter; size: 48; path: Icons.phoneCam; fg: "#16A34A"; bg: "#DCFCE7" }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: ph.phone.state === "error" ? qsTr("No code") : qsTr("Making the code…")
                    color: "#475569"; font.family: ph.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
        Column {
            anchors.left: codeBox.right; anchors.leftMargin: 20
            anchors.right: parent.right; anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: ph.phone.joinedName !== "" ? qsTr("%1 is here").arg(ph.phone.joinedName) : qsTr("Point your phone’s camera at the code")
                color: ph.c.text; font.family: ph.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: ph.phone.state === "error" ? ph.phone.errorText
                    : qsTr("A page opens in the phone’s own browser: nothing to install. Photos you take there come straight into this scan.")
                color: ph.c.muted; font.family: ph.t.font; font.pixelSize: Theme.fs(12)
            }
            Repeater {
                model: [{ d: Icons.wifi, text: ph.phone.network !== "" ? qsTr("%1 · a network you trust").arg(ph.phone.network) : qsTr("Looking at the network…"), ok: ph.phone.network !== "" },
                        { d: Icons.lock, text: qsTr("Locked with a one-time key"), ok: true },
                        { d: Icons.clock, text: ph.phone.state !== "open" ? qsTr("The door isn’t open yet") : ph.phone.pagesIn > 0 ? qsTr("%1 · open for %2 more").arg(ph.win.pagesText(ph.phone.pagesIn)).arg(ph.mmss(ph.phone.secondsLeft)) : qsTr("Open for %1 more").arg(ph.mmss(ph.phone.secondsLeft)), ok: false }]
                Row {
                    required property var modelData
                    spacing: 7
                    PathIcon { size: 14; lineWidth: Icons.stroke(size); path: modelData.d; color: modelData.ok ? ph.c.ok : ph.c.muted }
                    Text { text: modelData.text; color: ph.c.text; font.family: ph.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
        }
    }

    // ---- not a trusted network -------------------------------------------------------------
    Glass {
        visible: !ph.fixing && ph.phone.state === "untrusted"
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(440, parent.width - 40)
        height: untrusted.implicitHeight + 40
        Column {
            id: untrusted
            x: 20; y: 20
            width: parent.width - 40
            spacing: 10
            IconTile { size: 44; path: Icons.wifi; fg: ph.c.mono ? "#000000" : "#B45309"; bg: ph.c.mono ? "#FFFFFF" : "#FEF3C7" }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Phone scanning needs a network you trust")
                color: ph.t.text; font.family: ph.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("This computer is on %1, which isn’t marked as trusted. While the code is shown, Zirah lets one phone reach this computer over the network, so it only does that on networks you trust, such as your home.").arg(ph.phone.network !== "" ? "“" + ph.phone.network + "”" : qsTr("a network"))
                color: ph.t.text; font.family: ph.t.font; font.pixelSize: Theme.fs(13)
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Mark a network as trusted in Control Panel › Network. The scanner, the feeder and the glass still work here.")
                color: ph.t.muted; font.family: ph.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // ---- fix the edges of a page from the phone --------------------------------------------
    Item {
        id: fix
        visible: ph.fixing
        anchors.fill: parent
        anchors.margins: 16
        property var corners: []
        property int dragging: -1
        Connections {
            target: ph
            function onInfoChanged() { fix.corners = ph.info.corners ? ph.info.corners.slice() : [] }
        }
        Item {
            id: photoBox
            anchors.top: parent.top
            anchors.bottom: looks.top; anchors.bottomMargin: 14
            width: parent.width
            readonly property real k: ph.info.w ? Math.min(width / ph.info.w, height / ph.info.h) : 1
            Image {
                id: photo
                anchors.centerIn: parent
                width: ph.info.w ? ph.info.w * photoBox.k : 0
                height: ph.info.h ? ph.info.h * photoBox.k : 0
                source: ph.info.photo || ""
                autoTransform: true
                asynchronous: true
                sourceSize.width: 1600
                Canvas {
                    id: outline
                    anchors.fill: parent
                    onPaint: {
                        const g = getContext("2d")
                        g.reset()
                        const k = fix.corners
                        if (k.length !== 4) return
                        g.fillStyle = "rgba(0,0,0,0.35)"
                        g.beginPath(); g.rect(0, 0, width, height)
                        g.moveTo(k[0].x * width, k[0].y * height)
                        for (let i = 3; i >= 1; --i) g.lineTo(k[i].x * width, k[i].y * height)
                        g.closePath(); g.fill()
                        g.strokeStyle = ph.c.mono ? "#000000" : ph.c.accent
                        g.lineWidth = 2.5
                        g.beginPath(); g.moveTo(k[0].x * width, k[0].y * height)
                        for (let i = 1; i < 4; ++i) g.lineTo(k[i].x * width, k[i].y * height)
                        g.closePath(); g.stroke()
                    }
                    Connections { target: fix; function onCornersChanged() { outline.requestPaint() } }
                }
                Repeater {
                    model: fix.corners.length
                    Rectangle {
                        id: corner
                        required property int index
                        x: fix.corners[index].x * photo.width - 10; y: fix.corners[index].y * photo.height - 10
                        width: 20; height: 20; radius: 10
                        color: "#FFFFFF"
                        border.width: 3; border.color: ph.c.mono ? "#000000" : ph.c.accent
                        Accessible.role: Accessible.Button
                        Accessible.name: [qsTr("Top left corner"), qsTr("Top right corner"), qsTr("Bottom right corner"), qsTr("Bottom left corner")][index]
                        HoverHandler { id: cornerHover }
                        HoverTip { target: corner; hovered: cornerHover.hovered && fix.dragging < 0; text: corner.Accessible.name }
                        MouseArea {
                            anchors.fill: parent; anchors.margins: -8
                            cursorShape: Qt.SizeAllCursor
                            onPressed: fix.dragging = index
                            onPositionChanged: (m) => {
                                const p = mapToItem(photo, m.x, m.y)
                                const list = fix.corners.slice()
                                list[index] = { x: Math.max(0, Math.min(1, p.x / photo.width)), y: Math.max(0, Math.min(1, p.y / photo.height)) }
                                fix.corners = list
                            }
                            onReleased: { fix.dragging = -1; ScanSession.setCorners(ph.win.scan.picked, fix.corners) }
                        }
                    }
                }
                // The magnifier: the corner being dragged, up close
                Rectangle {
                    visible: fix.dragging >= 0
                    readonly property var at: fix.dragging >= 0 ? fix.corners[fix.dragging] : ({ x: 0, y: 0 })
                    x: Math.min(photo.width - width, at.x * photo.width + 24); y: Math.max(0, at.y * photo.height - height - 24)
                    width: 96; height: 96
                    radius: ph.c.mono ? 0 : 48
                    clip: true
                    border.width: 3; border.color: "#FFFFFF"
                    color: "#000000"
                    Image {
                        source: photo.source
                        autoTransform: true
                        sourceSize.width: 1600
                        width: photo.width * 3; height: photo.height * 3
                        x: 48 - parent.at.x * width; y: 48 - parent.at.y * height
                    }
                    Rectangle { anchors.centerIn: parent; width: 1; height: 24; color: ph.c.accent }
                    Rectangle { anchors.centerIn: parent; width: 24; height: 1; color: ph.c.accent }
                }
            }
        }
        Row {
            id: looks
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 10
            Repeater {
                model: [{ id: "colour", label: qsTr("Colour") }, { id: "grey", label: qsTr("Grey") }, { id: "bw", label: qsTr("Black & white") }, { id: "photo", label: qsTr("Photo") }]
                ScanTile {
                    required property var modelData
                    width: 84
                    label: modelData.label
                    on: (ph.info.look || "colour") === modelData.id
                    onClicked: ScanSession.setLook(ph.win.scan.picked, modelData.id)
                    // A little page in that look
                    Rectangle {
                        width: 40; height: 54
                        color: modelData.id === "photo" ? "#EFE7D8" : "#FFFFFF"
                        border.width: 1; border.color: ph.c.mono ? "#000000" : Qt.rgba(0.06, 0.09, 0.16, 0.15)
                        Column {
                            x: 6; y: 8; spacing: 4
                            Rectangle { width: 18; height: 3; color: modelData.id === "colour" && !ph.c.mono ? "#1D4ED8" : "#1E293B" }
                            Repeater {
                                model: 5
                                Rectangle { width: 26 - (index % 2) * 6; height: 2; color: modelData.id === "bw" || ph.c.mono ? "#000000" : modelData.id === "grey" ? "#9CA3AF" : "#A5B4C8" }
                            }
                        }
                    }
                }
            }
        }
    }
}
