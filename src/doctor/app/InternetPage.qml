import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Doctor

// Internet (board DoctorAround › Internet): Doctor checks each link in turn,
// this computer → Wi-Fi or the cable → the router → (the VPN) → the internet →
// names → websites, and says which one is stuck and what to do. It knocks
// only when this page opens or "Check again" is pressed (NetCheck.check);
// sound is read only while the page shows (NetCheck.watch), the microphone
// only while "Test the mic" runs.
DocPage {
    id: page
    title: qsTr("Internet")
    text: qsTr("Doctor checks each link in turn, and says which one is stuck.")
    move: NetCheck.busy ? "waiting" : verdict.tone === "ok" ? "happy" : verdict.tone === "bad" ? "thinking" : "calm"
    say: NetCheck.busy && NetCheck.progress !== "" ? NetCheck.progress + "…" : ""

    readonly property bool shown: page.visible && Window.window !== null && Window.window.visibility !== Window.Minimized
    onShownChanged: NetCheck.watch(shown)
    Component.onCompleted: {
        NetCheck.watch(shown)
        // A walk a minute old is still the answer; older, the page asks again
        if (NetCheck.checkedAt === 0 || Date.now() - NetCheck.checkedAt > 60000) NetCheck.check()
    }
    Component.onDestruction: NetCheck.watch(false)

    readonly property real contentWidth: Math.min(page.innerWidth, 1300)
    readonly property bool side: contentWidth >= 820
    readonly property var verdict: NetCheck.verdict
    readonly property var sound: NetCheck.sound
    readonly property var printers: NetCheck.printers

    tools: [
        PushButton {
            text: qsTr("Check again")
            icon: DoctorLook.icons.refresh
            enabled: !NetCheck.busy
            fontSize: 12.5
            onClicked: NetCheck.check()
        }
    ]

    // ---- small pieces ----
    component Pill: Rectangle {
        id: pill
        property string tone: "info"
        property string text: ""
        readonly property var tn: DoctorLook.tone(tone)
        width: pillText.implicitWidth + 18; height: 20
        radius: DoctorLook.pillR
        color: DoctorLook.mono ? DoctorLook.paper : tn.soft
        border.width: DoctorLook.mono ? 1 : 0
        border.color: DoctorLook.ink
        Text { id: pillText; anchors.centerIn: parent; text: pill.text; color: DoctorLook.mono ? DoctorLook.ink : pill.tn.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
    }
    component CardHead: Item {
        id: ch
        property string icon: ""
        property string title: ""
        property string tone: "none"
        property string pill: ""
        width: parent ? parent.width : 0
        height: 32
        AreaIcon { area: "net"; icon: ch.icon; size: 32 }
        Text { x: 42; width: parent.width - x - (chPill.visible ? chPill.width + 8 : 0); anchors.verticalCenter: parent.verticalCenter; text: ch.title; elide: Text.ElideRight; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
        Pill { id: chPill; visible: ch.pill !== ""; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; tone: ch.tone; text: ch.pill }
    }
    // A link of the chain: its round, its icon, its mark, its name and what it said
    component Node: Item {
        id: node
        property var item: ({})
        property int round: 52
        readonly property string tone: item.tone || "none"
        readonly property var tn: DoctorLook.tone(tone === "ok" ? "ok" : tone)
        width: 90
        height: round + nodeName.height + nodeNote.height + 10
        Accessible.role: Accessible.StaticText
        Accessible.name: (item.name || "") + ": " + (item.note || "")
        Rectangle {
            id: disc
            anchors.horizontalCenter: parent.horizontalCenter
            width: node.round; height: node.round
            radius: DoctorLook.square ? 0 : width / 2
            color: DoctorLook.mono ? DoctorLook.paper : node.tone === "none" ? DoctorLook.card : node.tn.soft
            border.width: node.tone === "bad" ? 2 : 1
            border.color: DoctorLook.mono ? DoctorLook.ink : node.tone === "bad" ? node.tn.fill : node.tone === "none" ? DoctorLook.cardBorder : node.tn.line
            PathIcon {
                anchors.centerIn: parent
                size: Math.round(node.round * 0.46)
                lineWidth: 2
                path: DoctorLook.icons[node.item.icon || "globe"] || ""
                color: DoctorLook.mono ? DoctorLook.ink : node.tone === "none" ? DoctorLook.muted : node.tn.ink
            }
            StatusIcon {
                visible: node.tone !== "none"
                x: parent.width - width + 4; y: parent.height - height + 4
                size: 20
                tone: node.tone
            }
        }
        Text { id: nodeName; y: node.round + 6; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: node.item.name || ""; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
        Text { id: nodeNote; anchors.top: nodeName.bottom; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: node.item.note || ""; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
    }
    // The line to a link: solid when it answers, dashed when it's where it broke or wasn't reached
    component Joint: Item {
        id: joint
        property string tone: "none"
        property bool upright: false
        readonly property color ink: DoctorLook.mono ? DoctorLook.ink : tone === "ok" || tone === "warn" ? DoctorLook.tone(tone).fill
                                                                    : tone === "bad" ? DoctorLook.tone("bad").fill : DoctorLook.line
        readonly property bool solid: tone === "ok" || tone === "warn"
        Repeater {
            model: joint.solid ? 1 : Math.max(1, Math.floor((joint.upright ? joint.height : joint.width) / 8))
            delegate: Rectangle {
                required property int index
                x: joint.upright ? (joint.width - 3) / 2 : (joint.solid ? 0 : index * 8)
                y: joint.upright ? (joint.solid ? 0 : index * 8) : (joint.height - 3) / 2
                width: joint.upright ? 3 : (joint.solid ? joint.width : 5)
                height: joint.upright ? (joint.solid ? joint.height : 5) : 3
                radius: 1.5
                color: joint.ink
            }
        }
    }

    // ---- the chain ----
    DocCard {
        id: chainCard
        width: page.contentWidth
        spacing: 12
        readonly property var nodes: NetCheck.nodes
        readonly property bool across: width - 32 >= nodes.length * 90 + (nodes.length - 1) * 16
        // Side by side, joined by lines, when there's room
        Item {
            visible: chainCard.across && chainCard.nodes.length > 0
            width: parent.width
            height: across.height
            Row {
                id: across
                width: parent.width
                readonly property real gap: chainCard.nodes.length > 1 ? (width - chainCard.nodes.length * 90) / (chainCard.nodes.length - 1) : 0
                Repeater {
                    model: chainCard.nodes
                    delegate: Row {
                        required property var modelData
                        required property int index
                        Joint {
                            visible: index > 0
                            width: across.gap; height: 52
                            tone: modelData.tone
                        }
                        Node { item: modelData }
                    }
                }
            }
        }
        // One under the other on a narrow window
        Column {
            visible: !chainCard.across && chainCard.nodes.length > 0
            width: parent.width
            Repeater {
                model: chainCard.nodes
                delegate: Column {
                    required property var modelData
                    required property int index
                    width: parent.width
                    Joint { visible: index > 0; upright: true; x: 15; width: 8; height: 16; tone: modelData.tone }
                    Row {
                        spacing: 12
                        Accessible.role: Accessible.StaticText
                        Accessible.name: modelData.name + ": " + modelData.note
                        Rectangle {
                            width: 38; height: 38
                            radius: DoctorLook.square ? 0 : 19
                            readonly property var tn: DoctorLook.tone(modelData.tone)
                            color: DoctorLook.mono ? DoctorLook.paper : modelData.tone === "none" ? DoctorLook.card : tn.soft
                            border.width: modelData.tone === "bad" ? 2 : 1
                            border.color: DoctorLook.mono ? DoctorLook.ink : modelData.tone === "none" ? DoctorLook.cardBorder : tn.fill
                            PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; path: DoctorLook.icons[modelData.icon] || ""; color: DoctorLook.mono ? DoctorLook.ink : modelData.tone === "none" ? DoctorLook.muted : parent.tn.ink }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            Text { text: modelData.name; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                            Text { text: modelData.note; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                }
            }
        }
        Row {
            visible: NetCheck.busy
            spacing: 8
            StatusIcon { tone: "now"; size: 16; anchors.verticalCenter: parent.verticalCenter }
            Text { anchors.verticalCenter: parent.verticalCenter; text: (NetCheck.progress || qsTr("Looking")) + "…"; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        }
    }

    // ---- what it means ----
    Rectangle {
        visible: (page.verdict.title || "") !== ""
        width: page.contentWidth
        height: verdictCol.height + 32
        radius: DoctorLook.cardR
        readonly property var tn: DoctorLook.tone(page.verdict.tone || "none")
        color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.card
        border.width: 1
        border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
        clip: true
        Rectangle { width: 4; height: parent.height; color: DoctorLook.mono ? DoctorLook.ink : parent.tn.fill }
        Column {
            id: verdictCol
            x: 22; y: 16
            width: parent.width - 40
            spacing: 10
            Row {
                width: parent.width
                spacing: 12
                StatusIcon { tone: page.verdict.tone || "none"; size: 30 }
                Column {
                    width: parent.width - 42
                    spacing: 3
                    Text { width: parent.width; text: page.verdict.title || ""; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
                    Text { width: parent.width; text: page.verdict.text || ""; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15 }
                }
            }
            // What was asked and what came back, in small type
            Rectangle {
                visible: (page.verdict.lines || []).length > 0
                width: parent.width
                height: linesCol.height + 16
                radius: DoctorLook.itemR
                color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.tone("none").soft
                border.width: DoctorLook.mono ? 1 : 0
                border.color: DoctorLook.ink
                Column {
                    id: linesCol
                    x: 10; y: 8
                    width: parent.width - 20
                    spacing: 2
                    Repeater {
                        model: page.verdict.lines || []
                        delegate: Text {
                            required property string modelData
                            width: linesCol.width
                            text: modelData
                            elide: Text.ElideRight
                            color: DoctorLook.text
                            font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
            }
            PushButton {
                visible: (page.verdict.action || "") !== ""
                text: page.verdict.button || ""
                primary: page.verdict.tone === "bad"
                fontSize: 12.5
                onClicked: Doctor.run(page.verdict.action)
            }
        }
    }

    // ---- sound and printers ----
    Flow {
        width: page.contentWidth
        spacing: 14
        readonly property real half: page.side ? (width - spacing) / 2 : width

        DocCard {
            width: parent.half
            spacing: 10
            CardHead {
                icon: DoctorLook.icons.sound
                title: qsTr("Sound")
                tone: page.sound.tone || "none"
                pill: page.sound.pill || ""
            }
            Text {
                visible: !NetCheck.soundHere || page.sound.text === undefined
                width: parent.width
                text: qsTr("Reading the sound…")
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Text {
                visible: page.sound.text !== undefined
                width: parent.width
                textFormat: Text.StyledText
                text: (page.sound.text || "") + " " + (page.sound.micText || "")
                wrapMode: Text.Wrap
                color: DoctorLook.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15
            }
            // The microphone's level while it's tested: a bar for each tenth of a second
            Row {
                visible: NetCheck.micTesting || NetCheck.micLevels.length > 0
                height: 30
                spacing: 3
                Accessible.role: Accessible.Chart
                Accessible.name: qsTr("The microphone’s level")
                Repeater {
                    model: 24
                    delegate: Rectangle {
                        required property int index
                        readonly property real level: index < NetCheck.micLevels.length ? NetCheck.micLevels[index] : 0
                        anchors.bottom: parent.bottom
                        width: 6
                        height: Math.max(3, Math.min(1, level * 1.6) * 30)
                        radius: DoctorLook.square ? 0 : 2
                        color: DoctorLook.mono ? DoctorLook.ink : level > 0.02 ? DoctorLook.hues.net.fill : DoctorLook.track
                    }
                }
            }
            Text {
                visible: page.sound.fine === true
                width: parent.width
                text: qsTr("Nothing muted, nothing turned down to zero.")
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
            Flow {
                width: parent.width
                spacing: 8
                PushButton { text: qsTr("Play a test sound"); fontSize: 12; enabled: NetCheck.soundHere; onClicked: NetCheck.testSound() }
                PushButton { text: NetCheck.micTesting ? qsTr("Listening…") : qsTr("Test the mic"); fontSize: 12; enabled: NetCheck.soundHere && !NetCheck.micTesting; onClicked: NetCheck.testMic() }
                PushButton { text: qsTr("Open Sound"); fontSize: 12; onClicked: Doctor.openSettings("sound") }
            }
        }

        DocCard {
            width: parent.half
            spacing: 10
            CardHead {
                icon: DoctorLook.icons.printer
                title: qsTr("Printers")
                tone: page.printers.tone || "none"
                pill: NetCheck.printersRead ? (page.printers.pill || "") : ""
            }
            Text {
                width: parent.width
                textFormat: Text.StyledText
                text: NetCheck.printersRead ? (page.printers.text || "")
                      : NetCheck.checkedAt > 0 ? qsTr("Printing isn’t set up on this computer, or its service isn’t answering.")
                      : qsTr("Looked at with the rest.")
                wrapMode: Text.Wrap
                color: NetCheck.printersRead ? DoctorLook.text : DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15
            }
            Column {
                visible: (page.printers.printers || []).length > 1
                width: parent.width
                spacing: 4
                Repeater {
                    model: page.printers.printers || []
                    delegate: Item {
                        required property var modelData
                        width: parent.width
                        height: prName.implicitHeight
                        Accessible.role: Accessible.StaticText
                        Accessible.name: prName.text + ": " + prState.text
                        Rectangle {
                            y: (parent.height - height) / 2
                            width: 8; height: 8; radius: DoctorLook.square ? 0 : 4
                            color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.tone(modelData.state === "paused" ? "warn" : "ok").fill
                        }
                        Text { id: prName; x: 16; width: parent.width - x - prState.width - 8; text: modelData.name + (modelData.isDefault ? " " + qsTr("(the usual one)") : ""); elide: Text.ElideRight; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        Text {
                            id: prState
                            anchors.right: parent.right
                            text: (modelData.state === "paused" ? qsTr("Paused") : modelData.state === "printing" ? qsTr("Printing") : qsTr("Ready"))
                                  + (modelData.jobs === 1 ? " · " + qsTr("1 waiting") : modelData.jobs > 1 ? " · " + qsTr("%1 waiting").arg(modelData.jobs) : "")
                            color: DoctorLook.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }
            PushButton {
                text: qsTr("Open Printers")
                primary: page.printers.tone === "warn"
                fontSize: 12
                onClicked: Doctor.openSettings("printers")
            }
        }
    }

    Text {
        width: page.contentWidth
        text: qsTr("Doctor knocks on each link only when this page opens or you press Check again: no data is sent, and nothing runs in the background.")
        wrapMode: Text.Wrap
        color: DoctorLook.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
}
