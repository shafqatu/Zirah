import QtQuick
import Zirah.Ui

// The steps down the side when Zirah starts from the USB stick (Welcome's
// first screen there, and Install Zirah inside it): 1 Install or try,
// 2 Language & keyboard, 3 Install Zirah, 4 Restart, drawn as Welcome draws
// its steps, and a card at the foot (the stick, or the disk once Zirah is on it)
Item {
    id: side
    property int at: 1
    property int reached: 1
    // What each row says under it (four strings; "" for its own words)
    property var subs: ["", "", "", ""]
    property var canOpen: (n) => false
    signal opened(int n)
    // "disc": started from a DVD, and the words follow it (Welcome.medium, Setup.medium)
    property string medium: ""
    // The card at the foot
    property string footTitle: medium === "disc" ? qsTr("From the DVD") : qsTr("From the USB stick")
    property string footSub: ""
    property bool footDone: false     // Zirah is on the disk now (a green tick)

    readonly property var t: Theme.t
    readonly property color sideText: t.sideText
    readonly property color sideMuted: t.sideMuted
    readonly property bool solidSel: Look.gel || Look.classic || Look.mono
    readonly property color selBg: Look.mono ? Look.ink : Look.glassDark ? Qt.rgba(1, 1, 1, 0.12) : t.selBg
    readonly property color selFg: Look.mono ? Look.paper : solidSel ? t.selText : sideText

    readonly property var rows: [
        { n: 1, label: qsTr("Install or try"), sub: side.subs[0] || (side.medium === "disc" ? qsTr("What this DVD does") : qsTr("What this stick does")) },
        { n: 2, label: qsTr("Language & keyboard"), sub: side.subs[1] || qsTr("Carried to the computer") },
        { n: 3, label: qsTr("Install Zirah"), sub: side.subs[2] || qsTr("Where, then copying") },
        { n: 4, label: qsTr("Restart"), sub: side.subs[3] || qsTr("Into Zirah on its own disk") }
    ]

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
            Text { text: side.medium === "disc" ? qsTr("From the DVD") : qsTr("From the USB stick"); color: side.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(12) }
        }
    }

    Column {
        x: 10; y: head.y + Math.max(40 + 18, head.height + 4)   // (below the mark's words, however tall)
        width: parent.width - 20
        spacing: 2
        Repeater {
            model: side.rows
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property bool now: side.at === modelData.n
                readonly property bool done: side.reached > modelData.n && !now
                readonly property bool openable: side.canOpen(modelData.n) && !now
                width: parent.width
                // From where the letters really reach, as Welcome's steps
                // (Sidebar.qml): Nastaliq's tall letters go far above the
                // line its font gives; never closer than the Latin layout
                FontMetrics { id: nameFont; font: nameText.font }
                FontMetrics { id: subFont; font: subText.font }
                TextMetrics { id: nameInk; font: nameText.font; text: row.modelData.label }
                TextMetrics { id: subInk; font: subText.font; text: row.modelData.sub }
                readonly property real nameBase: Math.max(8 + nameFont.ascent, 3 - nameInk.tightBoundingRect.top)
                readonly property real subBase: nameBase + Math.max(Math.ceil(nameFont.height) - nameFont.ascent + 1 + subFont.ascent,
                                                                    nameInk.tightBoundingRect.bottom + 2 - subInk.tightBoundingRect.top)
                height: Math.max(47, Math.ceil(subBase + Math.max(subFont.descent + 4, subInk.tightBoundingRect.bottom + 3)))
                radius: Look.k.rowR
                color: now ? side.selBg : (mouse.containsMouse && openable ? Theme.t.sideHover : "transparent")
                gradient: now && Look.gel && Theme.t.selGrad.length === 2 && !Look.dk ? selGradient : null
                Gradient {
                    id: selGradient
                    GradientStop { position: 0; color: Theme.t.selGrad[0] || "transparent" }
                    GradientStop { position: 1; color: Theme.t.selGrad[1] || "transparent" }
                }
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.label + ", " + modelData.sub
                Rectangle {
                    x: 9; y: Math.round(row.nameBase - nameFont.ascent + 1)
                    width: 22; height: 22
                    radius: Look.square ? 0 : 11
                    color: row.done ? Look.tone.ok.fill : row.now ? (Look.mono ? Look.paper : Look.k.accFill) : "transparent"
                    border.width: row.done ? 0 : row.now ? (Look.mono ? 1.5 : 0) : 1.5
                    border.color: row.now ? Look.paper : Look.mono ? Look.ink : Look.dk ? Qt.rgba(1, 1, 1, 0.4) : Look.classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
                    Text {
                        visible: !row.done
                        anchors.centerIn: parent
                        text: String(row.modelData.n)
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
                Text {
                    id: nameText
                    x: 42; y: Math.round(row.nameBase - baselineOffset)
                    text: row.modelData.label
                    color: row.now ? side.selFg : side.sideText
                    font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: row.now ? Font.DemiBold : Font.Medium
                }
                Text {
                    id: subText
                    x: 42; y: Math.round(row.subBase - baselineOffset)
                    width: parent.width - 50
                    elide: Text.ElideRight
                    text: row.modelData.sub
                    color: row.now && side.solidSel ? side.selFg : side.sideMuted
                    font.family: side.t.font; font.pixelSize: Theme.fs(11)
                }
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: row.openable
                    cursorShape: row.openable ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: side.opened(row.modelData.n)
                }
            }
        }
    }

    // The stick, or the disk Zirah is on now
    Rectangle {
        id: foot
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
        IconBox {
            x: 10; anchors.verticalCenter: parent.verticalCenter
            width: 32; height: 32
            iconSize: 17
            readonly property var tone: side.footDone ? Look.tone.ok : Look.tone.none
            color: tone.soft
            ink: side.footDone ? tone.ink : side.sideText
            // a USB stick, or a disk
            path: side.footDone ? "M4 7h16v10H4z M8 12h.01 M12 12h5"
                                : "M9 3h6v6H9z M7 9h10v9a3 3 0 0 1-3 3h-4a3 3 0 0 1-3-3z M11 5h.01 M13 5h.01"
        }
        Column {
            x: 52; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 60
            spacing: 1
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: side.footTitle
                color: side.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: side.footSub
                color: side.sideMuted
                font.family: side.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }
}
