import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Phone
import "Glyphs.js" as G

// This phone: its battery through the day, ringing it, its music, what it
// shares, and unlinking it.
Flickable {
    id: page
    readonly property var win: Window.window
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ph: Phone.phone
    readonly property bool iphone: ph.kind === "iphone"
    readonly property var media: ph.media || ({})
    property bool confirm: false
    contentHeight: col.implicitHeight + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    Column {
        id: col
        x: 22; y: 20; width: page.width - 44; spacing: 14
        // The phone now
        Rectangle {
            width: parent.width; height: 150
            radius: page.c.radius
            color: page.win.soft("teal", page.win.dark ? 0.14 : 0.09); border.width: 1; border.color: page.win.soft("teal", 0.3)
            BatteryRing { id: ring; x: 18; y: 18; size: 64; level: page.ph.battery === undefined ? -1 : page.ph.battery; charging: !!page.ph.charging
                          ink: page.c.text; okColor: page.win.fill("ok"); away: page.iphone ? !(page.ph.iphone && page.ph.iphone.map) : !page.ph.here }
            Column {
                x: 98; y: 18; width: 260; spacing: 3
                Text { text: page.ph.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                Text { text: page.iphone ? qsTr("iPhone · Bluetooth") : qsTr("Android · KDE Connect"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                Text { text: page.win.phoneWhere(page.ph); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                Text { text: qsTr("Linked %1").arg(Qt.formatDate(new Date((page.ph.linkedAt || 0) * 1000), "d MMMM")); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                Text { visible: page.ph.charging === true; text: qsTr("Charging"); color: page.win.tone("ok"); font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
            }
            // Today's battery
            Item {
                id: chart
                x: 380; y: 18; width: parent.width - x - 18; height: 110
                visible: width > 120 && (page.ph.batteryToday || []).length > 1
                readonly property var pts: page.ph.batteryToday || []
                readonly property real t0: new Date(new Date(page.win.now).setHours(0, 0, 0, 0)).getTime()
                Text { text: qsTr("Today"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                Shape {
                    y: 18; width: parent.width; height: parent.height - 34
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: page.win.fill("ok"); strokeWidth: 2; fillColor: "transparent"; joinStyle: ShapePath.RoundJoin
                        PathPolyline {
                            path: chart.pts.map(p => Qt.point(Math.max(0, Math.min(1, (p[0] - chart.t0) / 86400000)) * chart.width, (1 - Math.max(0, p[1]) / 100) * (chart.height - 34)))
                        }
                    }
                }
                Row {
                    y: parent.height - 14; width: parent.width
                    Repeater { model: ["00:00", "06:00", "12:00", "18:00"]
                        Text { required property string modelData; width: chart.width / 4; text: modelData; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(9.5) } }
                }
            }
        }

        Row {
            width: parent.width; spacing: 12
            visible: !page.iphone
            // Ring
            Rectangle {
                width: (parent.width - 12) / 2; height: 96; radius: page.c.radius
                color: page.ph.ringing ? page.win.soft("bad", 0.14) : page.c.card; border.width: 1; border.color: page.ph.ringing ? page.win.soft("bad", 0.5) : page.c.cardBorder
                IconTile { x: 14; y: 14; size: 34; path: G.ring; fg: "#DC2626"; bg: "#FEE2E2" }
                Column {
                    x: 60; y: 14; width: parent.width - 74; spacing: 3
                    Text { text: page.ph.ringing ? qsTr("Ringing %1").arg(page.ph.name) : qsTr("Ring my phone"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                           text: page.ph.ringing ? qsTr("Loud, even on silent. It stops when someone presses “Found it” on the phone, or Stop here.")
                                                 : qsTr("For a phone lost under a cushion: full volume, even on silent.") }
                }
                FButton { anchors.right: parent.right; anchors.rightMargin: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 10
                          danger: !!page.ph.ringing; primary: !page.ph.ringing; enabled: !!page.ph.here && page.ph.shares && page.ph.shares.ring !== false
                          text: page.ph.ringing ? qsTr("Stop ringing") : qsTr("Ring"); onClicked: Phone.ring(!page.ph.ringing) }
            }
            // Music on the phone
            Rectangle {
                width: (parent.width - 12) / 2; height: 96; radius: page.c.radius; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                IconTile { x: 14; y: 14; size: 34; path: G.music; fg: "#7C3AED"; bg: "#EDE9FE" }
                Column {
                    x: 60; y: 14; width: parent.width - 74; spacing: 3
                    Text { width: parent.width; elide: Text.ElideRight; text: page.media.title || qsTr("Nothing playing on the phone"); color: page.c.text
                           font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: page.media.player ? (page.media.artist ? page.media.artist + " · " : "") + qsTr("in %1").arg(page.media.player) : ""
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                }
                Row {
                    anchors.right: parent.right; anchors.rightMargin: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 10; spacing: 6
                    visible: !!page.media.player
                    // (Phone › Previous Track, Play the Music, Next Track: their names in the tip)
                    Repeater {
                        model: [["Previous", G.prev, "mediaPrevious", qsTr("Previous Track")],
                                ["PlayPause", page.media.isPlaying ? G.pause : G.play, "mediaPlayPause",
                                 page.media.isPlaying ? qsTr("Pause the Music") : qsTr("Play the Music")],
                                ["Next", G.next, "mediaNext", qsTr("Next Track")]]
                        Rectangle {
                            id: mediaButton
                            required property var modelData
                            readonly property string command: modelData[2]
                            width: 30; height: 30; radius: page.c.square ? 0 : 15; color: mm.containsMouse ? page.c.hover : Qt.alpha(page.c.text, 0.06)
                            PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.4; path: modelData[1]; color: page.c.text }
                            Accessible.role: Accessible.Button
                            Accessible.name: modelData[3]
                            MouseArea { id: mm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Phone.media(modelData[0]) }
                            HoverTip { target: mediaButton; hovered: mm.containsMouse; command: mediaButton.command; text: mediaButton.modelData[3] }
                        }
                    }
                }
            }
        }

        Text { text: qsTr("What it shares"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; topPadding: 4 }
        ShareGrid { width: parent.width }

        // Unlinking
        Rectangle {
            width: parent.width; height: un.implicitHeight + 28; radius: page.c.radius; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
            Column {
                id: un
                x: 14; y: 14; width: parent.width - 28 - unlinkButtons.width; spacing: 3
                Text { text: qsTr("Unlink %1").arg(page.ph.name || ""); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                       text: page.iphone ? qsTr("Forgets its messages here and removes the Bluetooth pairing. The iPhone keeps its own.")
                                         : qsTr("Forgets its messages here and its key: to link again, pair again. The phone keeps its own.") }
            }
            Row {
                id: unlinkButtons
                anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                FButton { visible: page.confirm; text: qsTr("Keep it"); onClicked: page.confirm = false }
                FButton { danger: true; text: page.confirm ? qsTr("Unlink now") : qsTr("Unlink…")
                          onClicked: { if (!page.confirm) page.confirm = true; else { page.confirm = false; Phone.unlink(page.ph.id) } } }
            }
        }
    }
}
