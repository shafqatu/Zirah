import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// A known virus: calm, then one choice. Locking it away is picked, because
// lists make mistakes.
PageBody {
    id: page
    readonly property var f: Check.found
    readonly property var files: f.files || []
    readonly property bool one: files.length === 1
    readonly property var art: VirusLook.art
    property string pick: "lock"
    spacing: 13
    note: f.note || ""
    Words {
        Layout.fillWidth: true
        Layout.preferredHeight: page.one ? 166 : 144
        hue: VirusLook.red
        move: "surprised"
        titleColor: VirusLook.badInk
        title: page.f.title || ""
        text: page.one ? qsTr("It does nothing until someone opens it. So don’t open it, and choose what happens to it.")
                       : qsTr("They do nothing until someone opens them. So don’t open them, and choose what happens to them.")
    }
    // The file, or the list of them
    PlainCard {
        Layout.fillWidth: true
        Layout.fillHeight: !page.one
        Layout.minimumHeight: page.one ? 0 : 126
        Layout.maximumHeight: page.one ? -1 : 2 + page.files.length * 62
        implicitHeight: page.one ? Math.max(74, 62) : 2 + Math.min(2, page.files.length) * 62
        ListView {
            id: list
            anchors.fill: parent; anchors.margins: 1
            clip: true
            interactive: contentHeight > height + 1
            boundsBehavior: Flickable.StopAtBounds
            model: page.files
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                width: list.width; height: page.one ? list.height : 62
                Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: VirusLook.line }
                IconBox { id: bug; x: 18; anchors.verticalCenter: parent.verticalCenter; size: page.one ? 46 : 38; path: VirusLook.icons.bug; hue: VirusLook.red }
                TwoLines {
                    anchors { left: bug.right; leftMargin: 16; right: tags.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    one: true; middle: true
                    titleSize: page.one ? 16 : 14
                    title: row.modelData.name
                    text: qsTr("%1 · on the list as %2").arg(row.modelData.place).arg(row.modelData.virus)
                }
                Row {
                    id: tags
                    anchors { right: parent.right; rightMargin: list.interactive ? 22 : 18; verticalCenter: parent.verticalCenter }
                    spacing: 10
                    Tag { visible: text !== ""; text: row.modelData.system || "" }
                    Tag { visible: text !== ""; text: row.modelData.does || ""; bad: row.modelData.test !== true }
                }
            }
        }
        ScrollBar { flickable: list; anchors { right: parent.right; rightMargin: 4; top: list.top; topMargin: 4; bottom: list.bottom; bottomMargin: 4 } }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: page.one
        Layout.minimumHeight: page.one ? 190 : 158
        spacing: 14
        Repeater {
            model: [{ id: "lock", hue: VirusLook.violet, title: page.one ? qsTr("Lock it away") : qsTr("Lock them away"), text: qsTr("Sealed for 30 days, in case the list is wrong") },
                    { id: "delete", hue: VirusLook.slate, title: page.one ? qsTr("Delete it") : qsTr("Delete them"), text: page.f.deleteText || "" },
                    { id: "leave", hue: VirusLook.red, title: page.one ? qsTr("Leave it there") : qsTr("Leave them there"), text: page.f.leaveText || "" }]
            delegate: Rectangle {
                id: choice
                required property var modelData
                readonly property bool on: page.pick === modelData.id
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: 100
                implicitHeight: page.one ? 190 : 158
                radius: VirusLook.heroR
                color: VirusLook.card
                border.width: on ? 2 : 1
                border.color: on ? VirusLook.accent : VirusLook.ringOff
                activeFocusOnTab: true
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.title
                Accessible.description: modelData.text
                Accessible.checked: on
                Accessible.onPressAction: page.pick = modelData.id
                Keys.onSpacePressed: page.pick = modelData.id
                Keys.onReturnPressed: { page.pick = modelData.id; Check.decide(page.pick) }
                Rectangle { visible: choice.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3; color: "transparent"; border.width: 2; border.color: VirusLook.accent }
                Rectangle {
                    id: shelf
                    x: choice.border.width; y: choice.border.width
                    width: parent.width - 2 * x; height: parent.height - labels.height - y
                    radius: Math.max(0, parent.radius - 1); bottomLeftRadius: 0; bottomRightRadius: 0   // the other way round, software drawing takes it for solid and leaves dirt in the corners
                    color: VirusLook.hue(choice.modelData.hue).soft
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: VirusLook.line }
                    VirusArt {
                        anchors.fill: parent; anchors.margins: 8
                        vw: 192; vh: 112
                        Item {   // a safe with the beetle in it
                            visible: choice.modelData.id === "lock"
                            VirusPath { d: "M44 12h104v84H44z"; fill: page.art.metal; stroke: page.art.line; line: 2.6 }
                            VirusPath { d: "M54 22h84v64H54z"; fill: page.art.paper; stroke: page.art.line; line: 2 }
                            VirusPath { d: "M54 96v6h16v-6z M122 96v6h16v-6z"; fill: page.art.line }
                            VirusBug { cx: 80; cy: 54; size: 0.72 }
                            VirusPath { d: "M104 22v64"; stroke: page.art.line; line: 2; opacity: 0.45 }
                            VirusPath { d: "M105 54a13 13 0 1 0 26 0a13 13 0 1 0 -26 0z"; fill: page.art.v; stroke: page.art.line; line: 2.4 }
                            VirusPath { d: "M118 45v18 M109 54h18"; stroke: page.art.paper; line: 3 }
                        }
                        Item {   // a bin
                            visible: choice.modelData.id === "delete"
                            VirusPath { d: "M66 34h60l-6 64H72z"; fill: page.art.metal; stroke: page.art.line; line: 2.6 }
                            VirusPath { d: "M60 26h72v9H60z M86 17h20v9H86z"; fill: page.art.metal; stroke: page.art.line; line: 2.6 }
                            VirusPath { d: "M82 46l2 40 M96 46v40 M110 46l-2 40"; stroke: page.art.line; line: 3; opacity: 0.6 }
                        }
                        Item {   // still where it was
                            visible: choice.modelData.id === "leave" && Check.what.removable === true
                            VirusPath { d: "M36 30a10 10 0 0 1 10-10h74v68H46a10 10 0 0 1-10-10z"; fill: page.art.stick; stroke: page.art.line; line: 2.6 }
                            VirusPath { d: "M120 32h34v44h-34z"; fill: page.art.metal; stroke: page.art.line; line: 2.6 }
                            VirusPath { d: "M130 42h12v8h-12z M130 58h12v8h-12z"; fill: page.art.line }
                            VirusBug { cx: 78; cy: 54; size: 0.72 }
                        }
                        Item {
                            visible: choice.modelData.id === "leave" && Check.what.removable !== true
                            VirusPath { d: "M48 18h34l10 12h52a5 5 0 0 1 5 5v56a5 5 0 0 1-5 5H48a5 5 0 0 1-5-5V23a5 5 0 0 1 5-5z"; fill: page.art.stick; stroke: page.art.line; line: 2.6 }
                            VirusBug { cx: 96; cy: 62; size: 0.72 }
                        }
                    }
                }
                Item {
                    id: labels
                    anchors.bottom: parent.bottom
                    width: parent.width; height: Math.max(82, words.implicitHeight + 28)
                    RadioDot { x: 16; anchors.verticalCenter: parent.verticalCenter; on: choice.on }
                    TwoLines { id: words; x: 46; width: parent.width - 60; anchors.verticalCenter: parent.verticalCenter; titleSize: 14.5; title: choice.modelData.title; text: choice.modelData.text }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { page.pick = choice.modelData.id; choice.forceActiveFocus() } }
            }
        }
    }
    PlainCard {
        visible: !!page.f.tell
        Layout.fillWidth: true
        implicitHeight: Math.max(64, tellWords.implicitHeight + 24)
        IconBox { id: who; x: 18; anchors.verticalCenter: parent.verticalCenter; size: 38; path: page.f.tellIcon === "globe" ? VirusLook.icons.globe : VirusLook.icons.people; hue: VirusLook.blue }
        TwoLines { id: tellWords; anchors { left: who.right; leftMargin: 14; right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } title: page.f.tell || ""; text: page.f.tellText || "" }
    }
    Text {
        visible: !!page.f.problem
        Layout.fillWidth: true
        text: page.f.problem || ""; textFormat: Text.PlainText; wrapMode: Text.Wrap
        color: VirusLook.badInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
    buttons: [
        PushButton { height: 32; visible: page.one; text: qsTr("Show in Files"); property string command: "showInFiles"; onClicked: Check.showInFiles() },
        PushButton {
            height: 32; primary: true; enabled: !Check.busy
            property string command: ({ lock: "lockAway", delete: "deleteFound", leave: "leaveThere" })[page.pick] || ""
            text: Check.busy ? qsTr("One moment…") : page.pick === "lock" ? (page.one ? qsTr("Lock it away") : qsTr("Lock them away")) : page.pick === "delete" ? (page.one ? qsTr("Delete it") : qsTr("Delete them"))
                : (page.one ? qsTr("Leave it there") : qsTr("Leave them there"))
            onClicked: Check.decide(page.pick)
        }
    ]
}
