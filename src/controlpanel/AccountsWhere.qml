import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "Paint.js" as Paint
import "AccountsParts.js" as P

// Accounts › Where it goes (the board "Accounts", step "Where it goes"):
// calendars and contacts live on this computer's encrypted disk and travel
// only to the person's own accounts. Struck through on the right, what never
// happens: no service of Zirah's in between, no pictures fetched by address,
// no online people search, no reports. Below, what each account moved today
// (zirah-pim counts it; Network Monitor names the same traffic) and when
// syncing happens.
Column {
    id: wg
    property var accounts: []
    property var traffic: ({})
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var green: Paint.hue("#16A34A", t, c)
    readonly property var deep: Paint.deep("#0EA5E9", t, c)
    readonly property var syncing: accounts.filter((a) => (a.calendar && a.calendar.on) || (a.contacts && a.contacts.on)).slice(0, 4)
    readonly property var never: [
        [qsTr("Other servers"), qsTr("No sync service of Zirah’s, no cloud in between")],
        [qsTr("Pictures from the web"), qsTr("No avatars fetched by e-mail address")],
        [qsTr("Online people search"), qsTr("No company directory lookups")],
        [qsTr("Reports about you"), qsTr("No counts, no crash data, nothing")]]

    function how(a) {
        if (a.kind === "google") return qsTr("Calendar and contacts: CalDAV, CardDAV")
        if (a.kind === "microsoft") return qsTr("Microsoft Graph: calendar and contacts")
        if (a.kind === "webcal") return qsTr("A calendar link: fetched, nothing sent")
        if (a.kind === "icloud") return qsTr("Apple’s servers: CalDAV, CardDAV")
        if (a.kind === "fastmail") return qsTr("Fastmail’s servers: CalDAV, CardDAV")
        return qsTr("Your own server: CalDAV, CardDAV")
    }

    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("What leaves this computer, and where it goes")
        color: wg.c.text; font.family: wg.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }

    PageHero {
        width: parent.width
        hue: "#16A34A"
        Item {
            id: map
            width: parent.width
            height: 300
            readonly property real s: width / 760
            readonly property real nodeW: Math.min(230, 210 * s)
            readonly property real coreX: 270 * s
            readonly property real coreW: 210 * s
            readonly property real coreY: 112
            readonly property real coreH: 66
            readonly property int n: Math.max(1, wg.syncing.length)
            function leftY(i) { return n === 1 ? 120 : 14 + i * (272 - 46) / (n - 1) }
            function rightY(i) { return 2 + i * 76 }

            // Lines: solid to the accounts, dashed and crossed out to what never happens
            Repeater {
                model: wg.syncing.length
                delegate: Shape {
                    id: ln
                    required property int index
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: wg.c.mono ? wg.c.text : wg.green.mid
                        strokeWidth: 3; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                        startX: map.coreX; startY: map.coreY + map.coreH / 2
                        PathCubic {
                            x: map.nodeW; y: map.leftY(ln.index) + 24
                            control1X: map.coreX - 30 * map.s; control1Y: map.coreY + map.coreH / 2
                            control2X: map.nodeW + 30 * map.s; control2Y: map.leftY(ln.index) + 24
                        }
                    }
                }
            }
            Repeater {
                model: wg.never.length
                delegate: Item {
                    id: nl
                    required property int index
                    anchors.fill: parent
                    readonly property real y1: map.coreY + map.coreH / 2
                    readonly property real y2: map.rightY(index) + 28
                    readonly property real x1: map.coreX + map.coreW
                    readonly property real x2: map.width - map.nodeW
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: wg.c.mono ? wg.c.text : Paint.alpha(wg.c.muted, 0.7)
                            strokeWidth: 2; fillColor: "transparent"
                            strokeStyle: ShapePath.DashLine; dashPattern: [2, 2.5]
                            startX: nl.x1; startY: nl.y1
                            PathCubic {
                                x: nl.x2; y: nl.y2
                                control1X: (nl.x1 + nl.x2) / 2; control1Y: nl.y1
                                control2X: (nl.x1 + nl.x2) / 2; control2Y: nl.y2
                            }
                        }
                    }
                    // The cross, halfway
                    PathIcon {
                        x: (nl.x1 + nl.x2) / 2 - 8; y: (nl.y1 + nl.y2) / 2 - 8
                        size: 16; lineWidth: 3.2
                        color: wg.c.mono ? wg.c.text : wg.c.bad
                        path: "M6 6l12 12 M18 6L6 18"
                    }
                }
            }

            // The accounts it syncs with
            Repeater {
                model: wg.syncing
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    x: 0; y: map.leftY(index)
                    width: map.nodeW; height: 48
                    radius: wg.c.square ? 0 : 10
                    color: wg.c.mono ? wg.c.bg : wg.t.dark ? Paint.alpha("#FFFFFF", 0.08) : "#FFFFFF"
                    border.width: wg.c.mono ? 1.5 : 1
                    border.color: wg.c.mono ? wg.c.text : wg.green.border
                    Column {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 20
                        Text { width: parent.width; elide: Text.ElideMiddle; text: (modelData.email || modelData.label) + (modelData.kind === "google" ? " · Google" : ""); color: wg.c.text; font.family: wg.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: wg.how(modelData); color: wg.c.muted; font.family: wg.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
            Rectangle {
                visible: wg.syncing.length === 0
                x: 0; y: map.leftY(0)
                width: map.nodeW; height: 48
                radius: wg.c.square ? 0 : 10
                color: "transparent"
                border.width: 1; border.color: wg.green.border
                Text { anchors.centerIn: parent; width: parent.width - 20; wrapMode: Text.Wrap; text: qsTr("No accounts sync yet: everything stays here"); color: wg.c.muted; font.family: wg.t.font; font.pixelSize: Theme.fs(11.5) }
            }

            // This computer
            Rectangle {
                x: map.coreX; y: map.coreY
                width: map.coreW; height: map.coreH
                radius: wg.c.square ? 0 : 12
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: wg.deep.a }
                    GradientStop { position: 1; color: wg.deep.b }
                }
                border.width: wg.c.mono ? 0 : 0
                Row {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 24; lineWidth: 2; color: wg.deep.text; path: P.icon.lock }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: map.coreW - 58
                        Text { text: qsTr("This computer"); color: wg.deep.text; font.family: wg.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Every event and card, on the encrypted disk"); color: wg.deep.muted; font.family: wg.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }

            // What never happens
            Repeater {
                model: wg.never
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    x: map.width - map.nodeW; y: map.rightY(index)
                    width: map.nodeW; height: 56
                    radius: wg.c.square ? 0 : 10
                    color: "transparent"
                    opacity: 0.8
                    border.width: 1
                    border.color: wg.c.mono ? wg.c.text : Paint.alpha(wg.c.muted, 0.6)
                    Column {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 20
                        Text { width: parent.width; elide: Text.ElideRight; text: modelData[0]; font.strikeout: true; color: wg.c.text; font.family: wg.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData[1]; color: wg.c.muted; font.family: wg.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }
    }

    Row {
        width: parent.width
        spacing: 14
        // What each account moved today
        Card {
            width: Math.floor((parent.width - 14) * 0.55)
            padding: 14
            spacing: 10
            Row {
                width: parent.width
                spacing: 8
                NetIconBox { width: 26; glyph: 14; hue: "#0EA5E9"; path: P.icon.refresh }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Calendar & Contacts sync, today"); color: wg.c.text; font.family: wg.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("as Network Monitor sees it"); color: wg.c.muted; font.family: wg.t.font; font.pixelSize: Theme.fs(11) }
            }
            Repeater {
                id: bars
                model: wg.accounts.filter((a) => a.kind !== "mail")
                readonly property real most: Math.max(1, ...wg.accounts.map((a) => wg.traffic[a.id] || 0))
                delegate: Row {
                    required property var modelData
                    readonly property real bytes: wg.traffic[modelData.id] || 0
                    width: parent.width
                    spacing: 10
                    Text { width: parent.width * 0.36; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideMiddle; text: modelData.email || modelData.label; color: wg.c.text; font.family: wg.t.font; font.pixelSize: Theme.fs(12) }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width * 0.44; height: 8
                        radius: wg.c.square ? 0 : 4
                        color: wg.c.mono ? wg.c.bg : Paint.alpha(wg.c.text, 0.08)
                        border.width: wg.c.mono ? 1 : 0; border.color: wg.c.text
                        Rectangle {
                            width: parent.width * Math.min(1, bytes / bars.most); height: parent.height
                            radius: parent.radius
                            color: wg.c.mono ? wg.c.text : P.kind(modelData.kind).hue
                        }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: bytes > 0 ? P.size(bytes) : qsTr("nothing"); color: wg.c.muted; font.family: wg.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            Text {
                visible: wg.accounts.length === 0
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("No accounts: nothing left this computer.")
                color: wg.c.muted; font.family: wg.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        // When it syncs
        Card {
            width: parent.width - Math.floor((parent.width - 14) * 0.55) - 14
            padding: 14
            spacing: 8
            Text { text: qsTr("When it syncs"); color: wg.c.text; font.family: wg.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Repeater {
                model: [[qsTr("Usually"), qsTr("Every 5 minutes, and at once when you open Calendar or Contacts or change something")],
                        [qsTr("Web calendars"), qsTr("Twice a day")],
                        [qsTr("Asleep"), qsTr("Catches up when you wake the computer; missed reminders come then")],
                        [qsTr("Removed"), qsTr("An account removed here leaves this computer at once; the server keeps its copy")]]
                delegate: Row {
                    required property var modelData
                    width: parent.width
                    spacing: 10
                    Text { width: 92; text: modelData[0]; color: wg.c.text; font.family: wg.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
                    Text { width: parent.width - 102; wrapMode: Text.Wrap; text: modelData[1]; color: wg.c.muted; font.family: wg.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
        }
    }
}
