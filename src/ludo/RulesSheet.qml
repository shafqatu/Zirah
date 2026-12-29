import QtQuick
import Zirah.Ui
import Zirah.Ludo
import "icons.js" as I

// The rules (step 6): classic with its switches, quick or teams, the wait
// timer and the board's look. The host picks them before the game starts;
// everyone else (and everyone, once it's started) only reads them.
Item {
    id: sheet
    property var win
    signal done()
    readonly property var lu: win.lu
    readonly property bool canChange: (win.role === "setup" || win.role === "host") && win.phase === "waiting"
    property var r: ({})
    onVisibleChanged: if (visible) r = Ludo.rules()
    function set(k, v) { const n = Object.assign({}, r); n[k] = v; r = n }

    Rectangle { anchors.fill: parent; color: sheet.lu.scrim; MouseArea { anchors.fill: parent; onClicked: sheet.done() } }
    Keys.onEscapePressed: sheet.done()

    Rectangle {
        id: box
        anchors.centerIn: parent
        width: 520
        height: Math.min(col.implicitHeight + 52, sheet.height - 24)
        radius: Theme.c.square ? 0 : 16
        color: sheet.lu.sheet
        border.color: sheet.lu.sheetLine
        MouseArea { anchors.fill: parent }
        // Taller than the window (the smallest one, longer words): the rules scroll
        Flickable {
            x: 26; y: 26
            width: parent.width - 52
            height: parent.height - 52
            contentHeight: col.implicitHeight
            clip: true
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: col
                width: parent.width
                spacing: 12
                Row {
                    spacing: 11
                    IconBox { icon: I.P.flag; hue: "violet"; lu: sheet.lu; boxSize: 34; anchors.verticalCenter: parent.verticalCenter }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        Words { text: qsTr("Rules for this game"); size: 18; weight: Font.Bold }
                        Words {
                            text: sheet.canChange ? qsTr("Everyone sees them before they join.") : win.role === "guest" ? qsTr("The host picked these rules.") : qsTr("The game has started: these stay as they are.")
                            size: 12.5; muted: true
                        }
                    }
                }
                Column {
                    width: parent.width
                    spacing: 6
                    Words { text: qsTr("Kind of game"); size: 12.5; weight: Font.Bold }
                    Segmented {
                        enabled: sheet.canChange
                        options: [{ label: qsTr("Classic"), value: "classic" }, { label: qsTr("Quick", "Ludo rules for a shorter game"), value: "quick" }, { label: qsTr("Teams 2 v 2"), value: "teams" }]
                        current: sheet.r.kind || "classic"
                        onPicked: (v) => sheet.set("kind", v)
                    }
                    Words { width: parent.width; text: qsTr("Quick: two pieces each, one starts out. Teams: Red with Yellow, Green with Blue."); size: 11.5; muted: true }
                }
                Column {
                    width: parent.width
                    Repeater {
                        model: [{ k: "sixToLeave", t: qsTr("A 6 to leave the yard"), s: qsTr("or any roll, for a quicker start") },
                                { k: "sixAgain", t: qsTr("A 6 rolls again"), s: qsTr("three 6s in a row pass the turn") },
                                // On unless the host turns it off (the user, 29 Dec 2026)
                                { k: "sixesFirst", t: qsTr("Roll all your 6s first"), s: qsTr("then move with each roll, in any order"), under: "sixAgain" },
                                { k: "safe", t: qsTr("Stars and start squares are safe"), s: qsTr("no one can be sent home there") },
                                { k: "capture", t: qsTr("Land on someone: they go home"), s: qsTr("the heart of Ludo") },
                                { k: "blocks", t: qsTr("Two of a colour block the way"), s: qsTr("others can’t pass a pair") },
                                { k: "exactHome", t: qsTr("Exact roll to reach home"), s: qsTr("a 4 short needs a 4") }]
                        delegate: Item {
                            id: ruleRow
                            required property var modelData
                            width: col.width
                            height: Math.max(ruleText.implicitHeight, 24) + 14
                            Column {
                                id: ruleText
                                width: parent.width - sw.width - 10
                                anchors.verticalCenter: parent.verticalCenter
                                Words { width: parent.width; text: ruleRow.modelData.t; size: 13; weight: Font.DemiBold }
                                Words { width: parent.width; text: ruleRow.modelData.s; size: 11.5; muted: true }
                            }
                            // A rule that only means something with another one on
                            readonly property bool needed: !ruleRow.modelData.under || sheet.r[ruleRow.modelData.under] === true
                            opacity: needed ? 1 : 0.5
                            Toggle {
                                id: sw
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                name: ruleRow.modelData.t
                                enabled: sheet.canChange && ruleRow.needed
                                checked: sheet.r[ruleRow.modelData.k] === true
                                onToggled: (on) => sheet.set(ruleRow.modelData.k, on)
                            }
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.c.divider }
                        }
                    }
                }
                Item {
                    width: parent.width
                    height: waitSeg.height
                    Column {
                        width: parent.width - waitSeg.width - 10
                        anchors.verticalCenter: parent.verticalCenter
                        Words { width: parent.width; text: qsTr("If someone waits too long"); size: 12.5; weight: Font.DemiBold }
                        Words { width: parent.width; text: sheet.r.waitPicked ? qsTr("the computer moves for them") : qsTr("the computer moves for them · set by itself: 1 min with players on other devices, else Never"); size: 11.5; muted: true }
                    }
                    Segmented {
                        id: waitSeg
                        anchors.right: parent.right
                        enabled: sheet.canChange
                        options: [{ label: qsTr("Never"), value: 0 }, { label: qsTr("30 s"), value: 30 }, { label: qsTr("1 min"), value: 60 }]
                        current: sheet.r.wait || 0
                        onPicked: (v) => { const n = Object.assign({}, sheet.r); n.wait = v; n.waitPicked = true; sheet.r = n }
                    }
                }
                Item {
                    width: parent.width
                    height: boardSeg.height
                    Column {
                        width: parent.width - boardSeg.width - 10
                        anchors.verticalCenter: parent.verticalCenter
                        Words { width: parent.width; text: qsTr("Board"); size: 12.5; weight: Font.DemiBold }
                        Words { width: parent.width; text: qsTr("pieces keep their shapes either way"); size: 11.5; muted: true }
                    }
                    // The board's look is this computer's own: anyone may change it
                    Segmented {
                        id: boardSeg
                        anchors.right: parent.right
                        options: [{ label: qsTr("Zirah’s look"), value: false }, { label: qsTr("Wooden"), value: true }]
                        current: Ludo.wooden
                        onPicked: (v) => { Ludo.wooden = v; sheet.set("wooden", v) }
                    }
                }
                Row {
                    anchors.right: parent.right
                    spacing: 10
                    PushButton { visible: sheet.canChange; text: qsTr("Cancel"); onClicked: sheet.done() }
                    PushButton {
                        text: sheet.canChange ? qsTr("Use these rules") : qsTr("Close")
                        primary: true
                        onClicked: { if (sheet.canChange) Ludo.setRules(sheet.r); sheet.done() }
                    }
                }
            }
        }
    }
}
