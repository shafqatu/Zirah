import QtQuick
import Zirah.Ui
import Zirah.Shell

// Narrowing a search down (Tab in the search box): kind, when and where, as
// chips that go into the search field; or typed (kind:pdf year:2025
// in:Documents after:1 Mar name:"tax return"), which turn into the same
// chips. Backspace in an empty field takes the last chip off.
Item {
    id: f
    property var launcher: null
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"

    component Pick: Rectangle {
        id: pick
        property string label: ""
        property bool on: false
        signal hit()
        width: pickText.implicitWidth + 22; height: 26
        radius: f.t.popRadius > 0 ? 13 : 0
        color: on ? (f.mono ? "#000000" : Qt.alpha(f.t.accent, 0.14)) : (pickMouse.containsMouse ? f.t.hover : "transparent")
        border.width: 1
        border.color: on ? (f.mono ? "#000000" : f.t.accent) : f.t.divider
        Text { id: pickText; anchors.centerIn: parent; text: pick.label; color: pick.on ? (f.mono ? "#FFFFFF" : f.t.accent) : f.t.text; font.family: f.t.font; font.pixelSize: Theme.fs(11.5); font.weight: pick.on ? Font.DemiBold : Font.Normal }
        MouseArea { id: pickMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pick.hit() }
    }
    component Heading: Text {
        color: f.t.muted; font.family: f.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold; font.letterSpacing: 0.6
    }

    Column {
        width: parent.width
        spacing: 10
        Text { text: qsTr("Narrow it down"); color: f.t.text; font.family: f.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
        Heading { text: qsTr("KIND") }
        Flow {
            width: parent.width; spacing: 6
            Pick { label: qsTr("All"); on: f.launcher && f.launcher.allKinds.length === 0; onHit: f.launcher.setKinds([]) }
            Repeater {
                model: [["document", qsTr("Documents")], ["pdf", qsTr("PDF")], ["picture", qsTr("Pictures")], ["music", qsTr("Music")],
                        ["video", qsTr("Videos")], ["sheet", qsTr("Spreadsheets")], ["folder", qsTr("Folders")], ["app", qsTr("Apps")], ["setting", qsTr("Settings")]]
                delegate: Pick {
                    required property var modelData
                    label: modelData[1]
                    on: f.launcher && f.launcher.allKinds.includes(modelData[0])
                    onHit: f.launcher.toggleKind(modelData[0])
                }
            }
        }
        Heading { text: qsTr("WHEN") }
        Flow {
            width: parent.width; spacing: 6
            Repeater {
                model: [["", qsTr("Any time")], ["today", qsTr("Today")], ["week", qsTr("This week")], ["month", qsTr("This month")],
                        ["year:" + new Date().getFullYear(), String(new Date().getFullYear())], ["year:" + (new Date().getFullYear() - 1), String(new Date().getFullYear() - 1)]]
                delegate: Pick {
                    required property var modelData
                    label: modelData[1]
                    on: f.launcher && f.launcher.pickedWhen === modelData[0]
                    onHit: f.launcher.setWhen(modelData[0])
                }
            }
        }
        Heading { text: qsTr("WHERE") }
        Flow {
            width: parent.width; spacing: 6
            Repeater {
                model: [["", qsTr("Everywhere")], ["Documents", qsTr("Documents")], ["Downloads", qsTr("Downloads")], ["Desktop", qsTr("Desktop")], ["Pictures", qsTr("Pictures")]]
                delegate: Pick {
                    required property var modelData
                    label: modelData[1]
                    on: f.launcher && f.launcher.pickedWhere === modelData[0]
                    onHit: f.launcher.setWhere(modelData[0])
                }
            }
        }
        Item { width: 1; height: 4 }
        Rectangle {
            width: parent.width; height: typed.height + 24
            radius: f.t.popRadius > 0 ? 9 : 0
            color: f.mono ? "#FFFFFF" : f.t.cardBg
            border.width: f.mono ? 1.5 : 1; border.color: f.mono ? "#000000" : f.t.cardBorder
            Column {
                id: typed
                x: 12; y: 12; width: parent.width - 24
                spacing: 8
                Text { text: qsTr("Or type them"); color: f.t.text; font.family: f.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Flow {
                    width: parent.width; spacing: 6
                    Repeater {
                        model: ["kind:pdf", "year:2025", "in:Documents", "after:1 Mar", "name:\"tax return\""]
                        delegate: Rectangle {
                            required property var modelData
                            width: code.implicitWidth + 12; height: 22
                            radius: f.t.popRadius > 0 ? 4 : 0
                            color: f.mono ? "#FFFFFF" : Qt.alpha(f.t.text, 0.06)
                            border.width: 1; border.color: f.t.divider
                            Text { id: code; anchors.centerIn: parent; text: modelData; color: f.t.text; font.family: f.t.monoFont || "monospace"; font.pixelSize: Theme.fs(10.5) }
                        }
                    }
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Typed words turn into chips as you type. Backspace on a chip removes it."); color: f.t.muted; font.family: f.t.font; font.pixelSize: Theme.fs(10.5) }
            }
        }
    }
}
