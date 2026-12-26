import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// The phone's panel under the top bar's teal item (canvas board
// PhoneDesktop, step "Top bar"): battery through the day, signal, Ring, Send
// the clipboard, Send files (Nearby Share), Messages, what's playing, the
// latest texts. An iPhone shows what it can: its texts and notifications.
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: Theme.dark
    readonly property bool shown: Shell.openPanel === "phone"
    readonly property var phones: PhoneLink.phones
    property string picked: ""
    readonly property var ph: phones.find(p => p.id === picked) || phones[0] || ({})
    readonly property bool iphone: ph.kind === "iphone"
    readonly property var latest: PhoneLink.cards.filter(c => c.kind === "text" && c.phone === ph.id).slice(0, 3)
    readonly property color teal: mono ? c.text : dark ? "#2DD4BF" : "#0D9488"
    width: 400
    height: col.implicitHeight + 28
    property real now: Date.now()
    Timer { running: panel.shown; interval: 30000; repeat: true; onTriggered: panel.now = Date.now() }

    component Tile: Rectangle {
        property string glyph: ""
        property string label: ""
        property bool on: false
        property bool enabled: true
        signal go()
        width: (col.width - 18) / 4; height: 58
        radius: panel.c.square ? 0 : 10
        opacity: enabled ? 1 : 0.45
        color: on ? Qt.alpha(panel.c.bad, 0.16) : tm.containsMouse ? panel.c.hover : (panel.dark ? Qt.rgba(1, 1, 1, 0.06) : panel.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.7))
        border.width: 1; border.color: panel.c.cardBorder
        Column {
            anchors.centerIn: parent; spacing: 4
            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 17; lineWidth: 2; path: glyph; color: on ? panel.c.bad : panel.c.text }
            Text { anchors.horizontalCenter: parent.horizontalCenter; text: label; color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(10.5) }
        }
        Accessible.role: Accessible.Button
        Accessible.name: label
        MouseArea { id: tm; anchors.fill: parent; hoverEnabled: true; enabled: parent.enabled; cursorShape: Qt.PointingHandCursor; onClicked: parent.go() }
    }

    Column {
        id: col
        x: 14; y: 14; width: parent.width - 28; spacing: 10
        // Which phone, how it is
        Item {
            width: parent.width; height: 40
            Rectangle {
                id: icon
                width: 34; height: 34; radius: panel.c.square ? 0 : 9; anchors.verticalCenter: parent.verticalCenter
                color: panel.mono ? "transparent" : Qt.alpha(panel.teal, 0.16); border.width: panel.mono ? 1 : 0; border.color: panel.c.text
                PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; color: panel.teal; path: "M8 2.5h8a2 2 0 0 1 2 2v15a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2v-15a2 2 0 0 1 2-2z M11 18.5h2" }
            }
            Column {
                anchors.left: icon.right; anchors.leftMargin: 10; anchors.right: seg.left; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                Text { width: parent.width; elide: Text.ElideRight; text: panel.ph.name || ""; color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; elide: Text.ElideRight; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10.5)
                    text: panel.iphone ? qsTr("iPhone · Bluetooth · linked since %1").arg(Say.date(new Date(panel.ph.since || panel.now), "hh:mm"))
                        : panel.ph.here ? qsTr("Android · %1 · linked since %2").arg((PhoneLink.status.network || {}).name || qsTr("Wi-Fi")).arg(Say.date(new Date(panel.ph.since || panel.now), "hh:mm"))
                        : qsTr("Android · not here now")
                }
            }
            Segmented {
                id: seg
                visible: panel.phones.length > 1
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                itemHeight: 22; fontSize: 10.5
                options: panel.phones.map(p => ({ label: p.kind === "iphone" ? qsTr("iPhone") : qsTr("Android"), value: p.id }))
                current: panel.ph.id
                onPicked: (v) => panel.picked = v
            }
        }
        // Battery and signal
        Row {
            visible: !panel.iphone
            width: parent.width; spacing: 8
            Rectangle {
                width: parent.width * 0.6; height: 92; radius: panel.c.square ? 0 : 12
                readonly property int level: panel.ph.battery === undefined ? -1 : panel.ph.battery
                color: panel.mono ? "transparent" : level >= 0 && level <= 20 ? "#B45309" : "#15803D"
                border.width: panel.mono ? 1 : 0; border.color: panel.c.text
                Row {
                    x: 12; y: 10; spacing: 6
                    Text { text: parent.parent.level >= 0 ? Say.digits(parent.parent.level + "%") : "–"; color: panel.mono ? panel.c.text : "#FFFFFF"
                           font.family: panel.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold }
                    Text { anchors.baseline: parent.children[0].baseline; text: panel.ph.charging ? qsTr("charging") : qsTr("not charging")
                           color: panel.mono ? panel.c.text : Qt.rgba(1, 1, 1, 0.85); font.family: panel.t.font; font.pixelSize: Theme.fs(10.5) }
                }
                Shape {
                    id: line
                    x: 12; y: 40; width: parent.width - 24; height: 34
                    readonly property var pts: panel.ph.batteryToday || []
                    readonly property real t0: new Date(new Date(panel.now).setHours(0, 0, 0, 0)).getTime()
                    readonly property real span: Math.max(3600000, panel.now - (pts.length ? pts[0][0] : panel.now))
                    readonly property real start: pts.length ? pts[0][0] : panel.now
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: panel.mono ? panel.c.text : "#FFFFFF"; strokeWidth: 2; fillColor: "transparent"
                        PathPolyline { path: line.pts.map(p => Qt.point((p[0] - line.start) / line.span * line.width, (1 - Math.max(0, p[1]) / 100) * line.height)) }
                    }
                }
                Row {
                    x: 12; y: parent.height - 16; width: parent.width - 24
                    Text { width: parent.width / 2; text: line.pts.length ? Say.date(new Date(line.start), "hh:mm") : ""; color: panel.mono ? panel.c.text : Qt.rgba(1, 1, 1, 0.8); font.family: panel.t.font; font.pixelSize: Theme.fs(9) }
                    Text { width: parent.width / 2; horizontalAlignment: Text.AlignRight; text: qsTr("now"); color: panel.mono ? panel.c.text : Qt.rgba(1, 1, 1, 0.8); font.family: panel.t.font; font.pixelSize: Theme.fs(9) }
                }
            }
            Rectangle {
                width: parent.width * 0.4 - 8; height: 92; radius: panel.c.square ? 0 : 12
                color: panel.dark ? Qt.rgba(1, 1, 1, 0.06) : panel.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.7); border.width: 1; border.color: panel.c.cardBorder
                readonly property var sig: { const s = panel.ph.signal || {}; const k = Object.keys(s); return k.length ? s[k[0]] : null }
                Text { x: 10; y: 10; text: qsTr("Signal"); color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold; font.capitalization: Font.AllUppercase }
                Row {
                    x: 10; y: 34; spacing: 3
                    Repeater {
                        model: 4
                        Rectangle { required property int index; width: 6; height: 8 + index * 6; anchors.bottom: parent.bottom; radius: 1
                                    color: parent.parent.sig && index < parent.parent.sig.bars ? (panel.mono ? panel.c.text : "#2563EB") : Qt.alpha(panel.c.text, 0.15) }
                    }
                    Text { leftPadding: 6; anchors.bottom: parent.bottom; text: parent.parent.sig ? parent.parent.sig.type : "–"; color: panel.c.text
                           font.family: panel.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                }
                Text { x: 10; y: parent.height - 22; text: parent.sig ? qsTr("SIM %1").arg(Object.keys(panel.ph.signal || {})[0]) : qsTr("No report"); color: panel.c.muted
                       font.family: panel.t.font; font.pixelSize: Theme.fs(10) }
            }
        }
        // What you can do
        Row {
            width: parent.width; spacing: 6
            Tile { visible: !panel.iphone; glyph: "M6 16V11a6 6 0 0 1 12 0v5l2 2H4z M10 20a2 2 0 0 0 4 0 M2.5 7.5l2-1.5 M21.5 7.5l-2-1.5"; label: panel.ph.ringing ? qsTr("Stop") : qsTr("Ring")
                   on: !!panel.ph.ringing; enabled: !!panel.ph.here && (panel.ph.shares || {}).ring !== false; onGo: PhoneLink.ring(panel.ph.id, !panel.ph.ringing) }
            Tile { visible: !panel.iphone; glyph: "M9 3.5h6v3H9z M7.5 5H5v15.5h14V5h-2.5"; label: qsTr("Send clipboard")
                   enabled: !!panel.ph.here && (panel.ph.shares || {}).clipboard !== false; onGo: { PhoneLink.sendClipboard(); Shell.togglePanel("phone") } }
            Tile { glyph: "M4 12l16-8-6 16-2.5-6.5z M11.5 13.5l8.5-9.5"; label: qsTr("Send files"); onGo: { Shell.launch("org.zirah.Nearby"); Shell.togglePanel("phone") } }
            Tile { glyph: "M20.5 12a8.5 8.5 0 0 1-12.3 7.6L3.5 20.5l1-4.4A8.5 8.5 0 1 1 20.5 12z"; label: qsTr("Messages"); onGo: { PhoneLink.openApp("messages", panel.ph.id); Shell.togglePanel("phone") } }
        }
        // Playing on the phone
        Rectangle {
            visible: !!(panel.ph.media && panel.ph.media.title)
            width: parent.width; height: 50; radius: panel.c.square ? 0 : 10
            color: panel.dark ? Qt.rgba(1, 1, 1, 0.06) : panel.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.7); border.width: 1; border.color: panel.c.cardBorder
            Rectangle { x: 10; anchors.verticalCenter: parent.verticalCenter; width: 30; height: 30; radius: 6
                        gradient: Gradient { GradientStop { position: 0; color: panel.mono ? "#000000" : "#F97316" } GradientStop { position: 1; color: panel.mono ? "#000000" : "#DB2777" } } }
            Column {
                x: 50; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 50 - 96
                Text { width: parent.width; elide: Text.ElideRight; text: (panel.ph.media || {}).title || ""; color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Playing on the phone · %1").arg((panel.ph.media || {}).player || ""); color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10) }
            }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; spacing: 4
                Repeater {
                    // (what the phone is asked, its picture, and its name)
                    model: [["Previous", "M18 5l-9 7 9 7z M6 5v14", qsTr("Previous")],
                            ["PlayPause", (panel.ph.media || {}).isPlaying ? "M8 5v14 M16 5v14" : "M8 5v14l11-7z", (panel.ph.media || {}).isPlaying ? qsTr("Pause") : qsTr("Play")],
                            ["Next", "M6 5l9 7-9 7z M18 5v14", qsTr("Next", "track")]]
                    Rectangle {
                        id: mediaButton
                        required property var modelData
                        width: 26; height: 26; radius: 13; color: mb.containsMouse ? panel.c.hover : "transparent"
                        PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.4; path: modelData[1]; color: panel.c.text }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData[2]
                        MouseArea { id: mb; anchors.fill: parent; hoverEnabled: true; onClicked: PhoneLink.media(panel.ph.id, modelData[0]) }
                        HoverTip { target: mediaButton; hovered: mb.containsMouse; text: mediaButton.modelData[2] }
                    }
                }
            }
        }
        // The latest texts
        Column {
            visible: panel.latest.length > 0
            width: parent.width; spacing: 4
            Text { text: qsTr("Latest"); color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold; font.capitalization: Font.AllUppercase }
            Repeater {
                model: panel.latest
                Item {
                    required property var modelData
                    width: col.width; height: 36
                    Rectangle { width: 26; height: 26; radius: 13; anchors.verticalCenter: parent.verticalCenter; color: panel.mono ? "transparent" : "#0EA5E9"; border.width: panel.mono ? 1 : 0
                                Text { anchors.centerIn: parent; text: (modelData.fromName || modelData.from || "#").split(" ").map(w => w[0]).join("").substring(0, 2).toUpperCase()
                                       color: panel.mono ? panel.c.text : "#FFFFFF"; font.pixelSize: 9; font.weight: Font.Bold } }
                    Column {
                        x: 34; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 34 - 40
                        Text { text: modelData.fromName || modelData.from || ""; color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: modelData.text || ""; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                    Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: Say.date(new Date(modelData.at), "hh:mm"); color: panel.c.muted
                           font.family: panel.t.font; font.pixelSize: Theme.fs(10) }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { PhoneLink.openApp("messages", panel.ph.id); Shell.togglePanel("phone") } }
                }
            }
        }
        Text {
            text: qsTr("Open Phone")
            color: panel.mono ? panel.c.text : panel.c.accent; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { PhoneLink.openApp("", panel.ph.id); Shell.togglePanel("phone") } }
        }
    }
}
