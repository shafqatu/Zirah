import QtQuick
import Zirah.Ui
import Zirah.InstallZirah

// The steps down the side: the mark, five numbered steps (a tick once done,
// what was chosen under each), Repair under "Something wrong?", and the
// stick Zirah runs from at the foot
Item {
    id: side
    property var host
    readonly property var t: Theme.t
    readonly property color sideText: t.sideText
    readonly property color sideMuted: t.sideMuted
    readonly property int at: host ? host.stepNumber : 1
    // Selection: the theme's own (solid in Gel, the classics and Mono; a wash in Frosted and Glass)
    readonly property bool solidSel: Look.gel || Look.classic || Look.mono
    readonly property color selBg: Look.mono ? Look.ink : Look.glassDark ? Qt.rgba(1, 1, 1, 0.12) : t.selBg
    readonly property color selFg: Look.mono ? Look.paper : solidSel ? t.selText : sideText

    function minutes(s) { return Math.max(1, Math.round(s / 60)) }
    function took(s) { return qsTr("Took %1 min %2 s").arg(Math.floor(s / 60)).arg(s % 60) }
    readonly property var rows: {
        const h = side.host
        if (!h) return []
        // The blue screen asks at the next start (the key is queued whenever
        // the computer can do Secure Boot, unless it trusts the key already)
        const asks = Setup.facts.secureBootCapable === true && Setup.facts.mokEnrolled !== true
        const disk = h.disk ? h.disk.model : ""
        const left = Setup.secondsLeft
        return [
            { n: 1, label: qsTr("Before you start"), sub: at > 1 ? qsTr("All fine") : qsTr("Checks this computer"), step: "before" },
            { n: 2, label: qsTr("Where"), step: "where",
              sub: at > 2 ? (h.mode === "beside" ? qsTr("%1, beside Windows").arg(disk) : h.mode === "own" ? qsTr("%1, your own parts").arg(disk) : qsTr("%1, whole disk").arg(disk))
                          : ["room", "parts", "check"].indexOf(h.step) >= 0 ? qsTr("Your own parts") : qsTr("Whole disk, beside Windows, or your own") },
            { n: 3, label: qsTr("Secure Boot"), step: "secureboot",
              sub: at > 3 ? (asks ? qsTr("Code %1").arg(Setup.code.split("").join(" "))
                                  : Setup.facts.secureBootCapable === true ? qsTr("Key trusted: nothing to do") : qsTr("None here: nothing to do"))
                          : qsTr("A code for the next start") },
            { n: 4, label: qsTr("Installing"), step: "installing",
              sub: at > 4 ? took(Setup.elapsed) : at === 4 ? (Setup.error !== "" ? qsTr("Stopped") : left >= 0 ? (minutes(left) === 1 ? qsTr("About a minute left") : qsTr("About %1 minutes left").arg(minutes(left))) : qsTr("About 6 minutes"))
                   : qsTr("About 6 minutes") },
            { n: 5, label: qsTr("Done"), sub: qsTr("What happens next"), step: "done" }
        ]
    }

    // The mark and the name
    Row {
        id: head
        x: 16; y: 18
        spacing: 11
        MarkPic { size: 40 }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text { text: qsTr("Zirah"); color: side.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
            Text { text: qsTr("Installer"); color: side.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(12) }
        }
    }

    component StepRow: Rectangle {
        id: row
        property bool now: false
        property bool done: false
        property string number: ""
        property string label: ""
        property string sub: ""
        property string icon: ""        // instead of a number (Repair)
        property bool canOpen: false
        signal opened()
        width: parent ? parent.width : 0
        // A longer under-text takes a second line rather than being cut
        height: Math.max(47, words.y + words.implicitHeight + 8)
        radius: Look.k.rowR
        color: now ? side.selBg : (mouse.containsMouse && canOpen ? Theme.t.sideHover : "transparent")
        gradient: now && Look.gel && Theme.t.selGrad.length === 2 && !Look.dk ? selGradient : null
        Gradient {
            id: selGradient
            GradientStop { position: 0; color: Theme.t.selGrad[0] || "transparent" }
            GradientStop { position: 1; color: Theme.t.selGrad[1] || "transparent" }
        }
        Accessible.role: Accessible.ListItem
        Accessible.name: label + ", " + sub
        // The number, or a tick
        Rectangle {
            visible: row.icon === ""
            x: 9; y: 9
            width: 22; height: 22
            radius: Look.square ? 0 : 11
            color: row.done ? Look.tone.ok.fill : row.now ? (Look.mono ? Look.paper : Look.k.accFill) : "transparent"
            border.width: row.done ? 0 : row.now ? (Look.mono ? 1.5 : 0) : 1.5
            border.color: row.now ? Look.paper : Look.mono ? Look.ink : Look.dk ? Qt.rgba(1, 1, 1, 0.4) : Look.classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
            Text {
                visible: !row.done
                anchors.centerIn: parent
                text: row.number
                color: row.now ? (Look.mono ? Look.ink : "#FFFFFF") : side.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold
            }
            PathIcon {
                visible: row.done
                anchors.centerIn: parent
                size: 13; lineWidth: 3
                path: "M5 12.5l4.5 4.5L19 7.5"
                color: Look.mono ? Look.paper : "#FFFFFF"
            }
        }
        PathIcon {
            visible: row.icon !== ""
            x: 11.5; y: 11.5
            size: 17; lineWidth: 2
            path: row.icon
            color: row.now ? (side.solidSel || Look.dk ? side.selFg : Look.k.acc) : side.sideText
        }
        Column {
            id: words
            x: 42; y: 8
            width: parent.width - 50
            spacing: 1
            Text {
                text: row.label
                color: row.now ? side.selFg : side.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: row.now ? Font.DemiBold : Font.Medium
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                text: row.sub
                color: row.now && side.solidSel ? side.selFg : side.sideMuted
                font.family: side.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: row.canOpen
            cursorShape: row.canOpen ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: row.opened()
        }
    }

    Column {
        id: steps
        x: 10; y: head.y + 40 + 14 + 4
        width: parent.width - 20
        spacing: 2
        Repeater {
            model: side.rows
            delegate: StepRow {
                required property var modelData
                number: String(modelData.n)
                label: modelData.label
                sub: modelData.sub
                now: side.at === modelData.n
                done: side.at > modelData.n && side.at !== 0
                // Back to a step already done, until installing starts
                canOpen: side.host && side.host.canGoTo(modelData.step)
                onOpened: side.host.go(modelData.step)
            }
        }
    }
    Text {
        id: wrong
        x: 19; y: steps.y + steps.height + 14
        text: qsTr("Something wrong?")
        color: side.sideMuted
        font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
    }
    StepRow {
        id: repairRow
        x: 10; y: wrong.y + wrong.height + 4
        width: side.width - 20
        icon: "M14.7 6.3a4 4 0 0 0-5.4 5.2L3 17.8V21h3.2l6.3-6.3a4 4 0 0 0 5.2-5.4l-2.6 2.6-2.4-.6-.6-2.4z"
        label: qsTr("Repair")
        sub: qsTr("When Zirah won’t start")
        now: side.at === 0
        canOpen: side.host && side.host.canGoTo("repair")
        onOpened: side.host.go("repair")
    }

    // The stick Zirah runs from (in a window too short for it under Repair, a small
    // screen at 150 %, it waits for more room)
    Rectangle {
        visible: y >= repairRow.y + repairRow.height + 8
        x: 10
        anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        width: parent.width - 20
        height: 53
        radius: Look.k.ir
        color: Look.mono ? Look.paper : Look.glassDark ? Qt.rgba(1, 1, 1, 0.06) : Look.classic ? Theme.t.cardBg : Look.dk ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(1, 1, 1, 0.7)
        border.width: 1
        border.color: Look.mono ? Look.ink : Look.classic ? Theme.t.cardBorder : Look.dk ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)
        Rectangle { visible: Look.classic; x: 1; y: 1; width: parent.width - 2; height: 1; color: Theme.t.bevelLight }
        Rectangle { visible: Look.classic; x: 1; y: 1; width: 1; height: parent.height - 2; color: Theme.t.bevelLight }
        StickPic { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 30 }
        Column {
            x: 52; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 60
            spacing: 1
            Text {
                text: Setup.facts.stick ? qsTr("Running from the stick") : qsTr("Running from this computer")
                color: side.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: [Setup.facts.stick || "", Setup.facts.version ? qsTr("Zirah %1").arg(Setup.facts.version) : ""].filter(s => s !== "").join(" · ")
                color: side.sideMuted
                font.family: side.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }
}
