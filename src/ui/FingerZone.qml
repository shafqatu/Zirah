import QtQuick

// "Touch the reader": the fingerprint glyph in a ring, with what's happening
// in words, for every place a finger works (the login and lock screens in
// steel and gold, the administrator card, Passwords' question, Control
// Panel's test). It only draws: whether a finger counts is the finger
// broker's word (src/securityd/fingerbroker.h), passed in as `state`.
//   state  waiting, retry, missed, matched, password (fingers rest or
//          aren't offered here), "" (nothing)
//   tries  misses on this question (3 allowed)
Item {
    id: zone
    property string state: "waiting"
    property int tries: 0
    property bool steel: false            // the login and lock screens' steel and gold
    property bool compact: false          // the glyph and one line, for cards
    property string title: qsTr("Touch the reader")
    property string text: ""
    property int glyph: compact ? 40 : 56
    readonly property var t: Theme.t
    readonly property bool mono: !steel && t.style === "mono"
    // The finger's colour: Users' purple, gold on steel
    readonly property color ink: steel ? (state === "missed" || state === "retry" ? "#FBBF24" : state === "matched" ? "#4ADE80" : state === "password" ? "#AEB4BE" : "#DDAE48")
                                       : mono ? "#000000"
                                       : state === "missed" || state === "retry" ? "#F59E0B"
                                       : state === "matched" ? (t.dark ? "#4ADE80" : "#16A34A")
                                       : state === "password" ? t.muted
                                       : (t.dark ? "#A78BFA" : "#9333EA")
    readonly property color soft: steel ? Qt.rgba(1, 1, 1, 0.06) : mono ? "#FFFFFF" : Qt.alpha(ink, t.dark ? 0.18 : 0.10)
    readonly property color textInk: steel ? "#F3F4F6" : t.text
    readonly property color mutedInk: steel ? "#AEB4BE" : t.muted
    readonly property string fingerPath: "M12 10.8v4.2 M9.2 9.6a2.9 2.9 0 0 1 5.6 0v6.2 M14.8 18.6a6.6 6.6 0 0 1-.7 1.7 M6.6 15.2V9.8a5.4 5.4 0 0 1 10.8 0v2.4 M9.2 13.4v2.8a5 5 0 0 0 1.4 3.4 M4 12.4V9.8a8 8 0 0 1 16 0v3 M5.8 4.6a10.2 10.2 0 0 1 12.4 0"
    visible: state !== ""
    implicitWidth: row.implicitWidth
    implicitHeight: Math.max(glyph + 12, words.implicitHeight)

    Row {
        id: row
        anchors.fill: parent
        spacing: 14
        Item {
            width: zone.glyph + 12; height: zone.glyph + 12
            anchors.verticalCenter: parent.verticalCenter
            // The halo breathes while it waits
            Rectangle {
                anchors.centerIn: parent
                width: zone.glyph + 12; height: width; radius: width / 2
                color: "transparent"
                border.width: zone.state === "waiting" && !zone.mono ? 5 : 0
                border.color: Qt.alpha(zone.ink, 0.16)
                SequentialAnimation on opacity {
                    running: zone.state === "waiting" && !Theme.reduceMotion
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.35; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                    NumberAnimation { to: 1; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                }
            }
            Rectangle {
                id: disc
                anchors.centerIn: parent
                width: zone.glyph; height: width; radius: width / 2
                color: zone.soft
                border.width: 2
                border.color: zone.ink
                opacity: zone.state === "password" ? 0.6 : 1
                PathIcon {
                    anchors.centerIn: parent
                    size: Math.round(zone.glyph * 0.56); lineWidth: 1.8
                    path: zone.state === "matched" ? "M5 12.5l4.5 4.5L19 7.5" : zone.fingerPath
                    color: zone.ink
                }
                // A miss shakes it, once
                SequentialAnimation on anchors.horizontalCenterOffset {
                    id: shake
                    running: false
                    NumberAnimation { to: 5; duration: 50 } NumberAnimation { to: -5; duration: 50 }
                    NumberAnimation { to: 3; duration: 50 } NumberAnimation { to: 0; duration: 50 }
                }
            }
        }
        Column {
            id: words
            width: row.width - zone.glyph - 12 - row.spacing
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: zone.state === "matched" ? qsTr("That’s you")
                    : zone.state === "missed" ? qsTr("Not a match. Try again, or type your password.")
                    : zone.state === "retry" ? qsTr("Lift your finger, then touch the reader again")
                    : zone.state === "password" ? qsTr("Type your password")
                    : zone.title
                color: zone.state === "missed" && zone.steel ? "#FBBF24" : zone.textInk
                font.family: zone.t.font; font.pixelSize: Theme.fs(zone.compact ? 13 : 14); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                visible: text !== ""
                text: zone.text
                color: zone.mutedInk
                font.family: zone.t.font; font.pixelSize: Theme.fs(12)
            }
            // Three tries on each question
            Row {
                visible: zone.tries > 0 && zone.state !== "matched"
                spacing: 5
                Repeater {
                    model: 3
                    delegate: Rectangle {
                        required property int index
                        width: 10; height: 10; radius: 5
                        color: index < zone.tries ? (zone.steel ? "#FBBF24" : zone.mono ? "#000000" : "#F59E0B") : "transparent"
                        border.width: index < zone.tries ? 0 : 1.5
                        border.color: zone.steel ? Qt.rgba(1, 1, 1, 0.4) : zone.mono ? "#000000" : Qt.alpha(zone.t.text, 0.3)
                    }
                }
                Text {
                    text: qsTr("tries on this question")
                    color: zone.mutedInk; font.family: zone.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
    }
    onStateChanged: if (state === "missed") shake.restart()
    Accessible.role: Accessible.StaticText
    Accessible.name: zone.state === "waiting" ? qsTr("Touch the fingerprint reader, or type your password") : zone.title
}
