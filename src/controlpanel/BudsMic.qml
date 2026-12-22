import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Your earbuds › Microphone: what happens to the music when a call starts (over
// the AirPods' own channel it stays in stereo; the ordinary way everything
// sounds like a phone), which bud listens, and five seconds to try it. The
// AirPods' own channel is AAC-ELD, read only with the "aac" add-on (the legal
// check, 21 Dec 2026): without it the service keeps them in headset mode
// (needsAac) and the page offers the add-on.
Column {
    id: part
    property var page
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var can: page ? page.can : ({})
    readonly property var now: page ? page.now : ({})
    readonly property bool ready: page ? page.ready : false
    readonly property var pr: page ? page.pr : ({})
    readonly property bool both: (can.stereoMic || 0) > 0
    readonly property bool headset: pr.headsetMode === true || !both
    readonly property bool needsAac: pr.needsAac === true
    width: parent ? parent.width : 0
    spacing: 10

    component Words: Text { color: part.c.text; font.family: part.t.font; font.pixelSize: Theme.fs(12.5); wrapMode: Text.Wrap }
    component Small: Text { color: part.c.muted; font.family: part.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }

    component Way: BudsTile {
        id: way
        property string title
        property string pill
        property string pillTone: ""
        property string after
        property string sub
        property bool drops: false
        implicitHeight: wayCol.implicitHeight + 26
        name: title
        readonly property color wave: part.c.mono ? part.c.text : !drops ? accentInk : Paint.isDark(part.c) ? "#A1A1AA" : "#64748B"
        Column {
            id: wayCol
            x: 14; y: 12; width: parent.width - 28
            spacing: 6
            Item {
                width: parent.width; height: Math.max(wayTitle.implicitHeight, wayPill.height)
                Words { id: wayTitle; width: parent.width - wayPill.width - 8; anchors.verticalCenter: parent.verticalCenter; text: way.title; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                NetPill { id: wayPill; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: way.pill; tone: way.pillTone }
            }
            Item {
                width: parent.width; height: wayA.implicitHeight
                Small { id: wayA; text: qsTr("Your music"); font.pixelSize: Theme.fs(11) }
                Small { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("A call starts"); font.pixelSize: Theme.fs(11) }
                Small { anchors.right: parent.right; text: way.after; font.pixelSize: Theme.fs(11) }
            }
            Item {
                id: lane
                width: parent.width; height: 64
                Shape {
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        scale: Qt.size(lane.width / 320, 1)
                        fillColor: "transparent"; strokeColor: way.wave; strokeWidth: 2; joinStyle: ShapePath.RoundJoin
                        PathSvg { path: EarbudArt.music(way.drops) }
                    }
                }
                Column {   // where the call starts
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 4; spacing: 3
                    Repeater { model: 9; delegate: Rectangle { width: 1; height: 3; color: part.c.muted } }
                }
            }
            Small { width: parent.width; text: way.sub; font.pixelSize: Theme.fs(12); lineHeight: 1.08 }
        }
    }

    BudsGrid {
        id: ways
        visible: part.both
        width: parent.width
        across: 2; narrow: 420; spacing: 12
        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("When an app uses the microphone")
        Way {
            width: ways.cell; height: ways.tall
            on: !part.headset
            enabled: !part.needsAac
            title: qsTr("Keep music in stereo"); pill: part.needsAac ? qsTr("Needs AAC") : qsTr("New"); pillTone: part.needsAac ? "" : "info"
            after: qsTr("stays the same")
            // (a development copy has no add-ons to offer, so nothing is below then)
            sub: part.needsAac ? (aacRow.addon.name === undefined ? qsTr("Your voice goes over the AirPods’ own channel, which needs the AAC add-on. Released copies of Zirah offer it on this page; this is a development copy.")
                                  : qsTr("Your voice goes over the AirPods’ own channel, which needs the AAC add-on below."))
                 : (part.can.stereoMic === 1 ? qsTr("Nobody has tried this on your model yet, so say if it fails.") + " " : "")
                   + qsTr("Your voice goes over the AirPods’ own channel. If they don’t answer, Zirah uses headset mode and says so.")
            onPicked: part.page.set("headsetMode", false)
        }
        Way {
            width: ways.cell; height: ways.tall
            on: part.headset
            drops: true
            title: qsTr("Headset mode"); pill: qsTr("Works everywhere")
            after: qsTr("like a phone call")
            sub: qsTr("What other headphones do: while the microphone is on, everything sounds like a phone.")
            onPicked: part.page.set("headsetMode", true)
        }
    }

    BudsGrid {
        id: second
        width: parent.width
        across: 2; narrow: 480; spacing: 12
        Way {   // the only way there is: nothing to pick
            visible: !part.both
            width: second.cell; height: second.tall
            pickable: false
            drops: true
            title: qsTr("While the microphone is on"); pill: qsTr("Headset mode")
            after: qsTr("like a phone call")
            sub: part.pr.brand === "other" ? qsTr("Everything sounds like a phone until the app lets go of the microphone. That’s how Bluetooth headphones work.")
                                           : qsTr("Everything sounds like a phone until the app lets go of the microphone. This model has no other way.")
        }
        Rectangle {
            visible: part.can.micSide === true
            width: second.cell; height: second.tall
            implicitHeight: sideCol.implicitHeight + 22
            radius: part.c.radius; color: part.c.card; border.width: 1; border.color: part.c.cardBorder
            Column {
                id: sideCol
                x: 12; y: 10; width: parent.width - 24
                spacing: 8
                Words { width: parent.width; text: qsTr("Which bud listens"); font.weight: Font.DemiBold }
                Row {
                    id: sides
                    width: parent.width
                    spacing: 8
                    Repeater {
                        model: [{ id: 0, label: qsTr("Automatic"), l: 1, r: 1 }, { id: 1, label: qsTr("Left"), l: 1, r: 0.25 }, { id: 2, label: qsTr("Right"), l: 0.25, r: 1 }]
                        delegate: BudsTile {
                            id: side
                            required property var modelData
                            width: Math.floor((sides.width - 16) / 3); height: 92
                            on: part.ready && part.now.micSide === modelData.id
                            enabled: part.ready
                            name: modelData.label
                            onPicked: part.page.set("micSide", modelData.id)
                            Row {
                                anchors.horizontalCenter: parent.horizontalCenter; y: 7
                                spacing: 4
                                Earbud { tall: 54; shape: part.pr.shape || "stem"; mirrored: true; opacity: side.modelData.l; night: Paint.isDark(part.c) }
                                Earbud { tall: 54; shape: part.pr.shape || "stem"; opacity: side.modelData.r; night: Paint.isDark(part.c) }
                            }
                            Text { x: 3; y: 67; width: parent.width - 6; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: side.modelData.label
                                   color: part.c.text; font.family: part.t.font; font.pixelSize: Theme.fs(12); font.weight: side.on ? Font.DemiBold : Font.Medium }
                        }
                    }
                }
            }
        }
        Rectangle {
            width: second.cell; height: second.tall
            implicitHeight: tryCol.implicitHeight + 22
            radius: part.c.radius; color: part.c.card; border.width: 1; border.color: part.c.cardBorder
            MicTry { id: mic }
            Column {
                id: tryCol
                x: 12; y: 10; width: parent.width - 24
                spacing: Math.max(8, (second.tall - 22 - tryTitle.implicitHeight - meter.height - tryRow.implicitHeight) / 2)
                Words { id: tryTitle; width: parent.width; text: qsTr("Try the microphone"); font.weight: Font.DemiBold }
                Row {
                    id: meter
                    width: parent.width; height: 46
                    spacing: 3
                    readonly property real one: (width - (mic.count - 1) * 3) / mic.count
                    Accessible.role: Accessible.Indicator
                    Accessible.name: mic.state === "listening" ? qsTr("Recording") : mic.state === "playing" ? qsTr("Playing it back") : qsTr("Nothing recorded")
                    Repeater {
                        model: mic.count
                        delegate: Rectangle {
                            required property int index
                            readonly property bool heard: index < mic.bars.length
                            readonly property bool past: mic.state === "playing" && index < mic.played * mic.count
                            anchors.verticalCenter: parent.verticalCenter
                            width: meter.one; height: heard ? Math.max(4, mic.bars[index] * 44) : 4
                            radius: part.c.square ? 0 : width / 2
                            color: !heard ? part.c.divider : part.c.mono ? part.c.text : mic.state === "playing" && !past ? Paint.alpha(part.c.ok, 0.35) : part.c.ok
                        }
                    }
                }
                Row {
                    id: tryRow
                    width: parent.width
                    spacing: 8
                    PushButton {
                        id: tryButton
                        height: 28; padding: 12; fontSize: 12.5; icon: EarbudArt.icons.mic
                        enabled: part.pr.connected === true || mic.state === "listening" || mic.state === "playing"
                        text: mic.state === "listening" ? qsTr("Stop") : mic.state === "playing" ? qsTr("Stop playing") : qsTr("Record five seconds")
                        onClicked: mic.state === "listening" || mic.state === "playing" ? mic.stop() : mic.start(part.page.micNode, part.page.sink ? part.page.sink.name : "")
                    }
                    Small {
                        width: parent.width - tryButton.width - 8
                        anchors.verticalCenter: parent.verticalCenter
                        color: mic.state === "failed" || mic.state === "silent" ? part.c.bad : part.c.muted
                        text: mic.state === "listening" ? (mic.bars.length === 0 ? qsTr("Starting…") : qsTr("Say something")) : mic.state === "playing" ? qsTr("This is how you sound")
                            : mic.state === "silent" ? qsTr("It heard nothing") : mic.state === "failed" ? qsTr("The microphone didn’t start") : qsTr("Played back, then deleted")
                    }
                }
            }
        }
    }

    Row {
        visible: part.page !== null && part.page.codec !== ""
        width: parent.width
        spacing: 8
        NetPill { id: codecPill; text: part.page ? part.page.codecName : ""; tone: "ok" }
        Small {
            width: parent.width - codecPill.width - 8; anchors.verticalCenter: codecPill.verticalCenter; font.pixelSize: Theme.fs(12)
            readonly property string codec: part.page ? part.page.codec : ""
            text: codec === "aac" && part.pr.brand === "apple" ? qsTr("Music goes out as AAC, the kind AirPods are made for.")
                : ["cvsd", "msbc", "lc3_swb", "lc3"].indexOf(codec) >= 0 ? qsTr("Headset mode is on now: an app uses the microphone.")
                : codec === "sbc" ? qsTr("Music goes out as SBC, the kind every Bluetooth headphone knows.")
                : qsTr("Music goes out as %1.").arg(part.page ? part.page.codecName : "")
        }
    }

    // AAC isn't in the image (the legal check, 21 Dec 2026): it's the "aac"
    // system add-on, offered here while music goes out as SBC or the AirPods'
    // microphone waits for it. It comes in at the next restart, when PipeWire
    // starts with the codec.
    Row {
        id: aacRow
        readonly property var addon: Addons.get("aac")
        readonly property bool getting: Addons.pending === "install:aac"
        property bool tried: false
        readonly property bool waiting: addon.installed === true && addon.merged !== true
        visible: part.page !== null && (part.page.codec === "sbc" || part.needsAac) && addon.name !== undefined && addon.merged !== true
        width: parent.width
        spacing: 8
        PushButton {
            id: aacButton
            visible: !aacRow.waiting
            height: 28; padding: 12; fontSize: 12.5
            enabled: !aacRow.getting && Addons.pending === ""
            text: aacRow.getting ? qsTr("Getting AAC…") : qsTr("Get AAC")
            onClicked: { aacRow.tried = true; Addons.clearError(); Addons.install("aac") }
        }
        Small {
            width: parent.width - (aacButton.visible ? aacButton.width + 8 : 0)
            anchors.verticalCenter: parent.verticalCenter; font.pixelSize: Theme.fs(12)
            color: aacRow.tried && Addons.error !== "" ? part.c.bad : part.c.muted
            text: aacRow.tried && Addons.error !== "" ? Addons.error
                : aacRow.waiting ? qsTr("AAC comes in when the computer restarts.")
                : part.needsAac ? (aacRow.addon.downloadSize > 0
                    ? qsTr("AirPods sound better in AAC, and their own microphone needs it. It's an add-on (%1) from Debian's non-free part: Fraunhofer's AAC library, whose licence gives no patent rights.").arg(Addons.bytes(aacRow.addon.downloadSize))
                    : qsTr("AirPods sound better in AAC, and their own microphone needs it. It's an add-on from Debian's non-free part: Fraunhofer's AAC library, whose licence gives no patent rights."))
                : aacRow.addon.downloadSize > 0
                    ? qsTr("AirPods and most earbuds sound better in AAC. It's an add-on (%1) from Debian's non-free part: Fraunhofer's AAC library, whose licence gives no patent rights.").arg(Addons.bytes(aacRow.addon.downloadSize))
                    : qsTr("AirPods and most earbuds sound better in AAC. It's an add-on from Debian's non-free part: Fraunhofer's AAC library, whose licence gives no patent rights.")
        }
    }
}
