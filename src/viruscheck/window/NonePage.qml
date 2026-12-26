import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// How it went when there's nothing to decide: no known virus (never "safe"),
// what it couldn't look into, and the way on for someone who isn't sure.
PageBody {
    id: page
    readonly property var r: Check.result
    readonly property var rows: Check.skipped
    note: r.note || ""
    noteBad: !!r.problem
    Words {
        Layout.fillWidth: true
        id: head
        Layout.preferredHeight: Math.max(186, Math.min(220, 150 + Theme.fs(36))) + head.extra
        move: page.r.move || "calm"
        title: page.r.title || ""
        text: page.r.text || ""
        Repeater {
            model: page.r.numbers || []
            delegate: Column {
                id: number
                required property var modelData
                width: Math.max(84, n.implicitWidth, t.implicitWidth)
                Text { id: n; anchors.horizontalCenter: parent.horizontalCenter; text: number.modelData.n; color: VirusLook.vInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.Bold }
                Text { id: t; anchors.horizontalCenter: parent.horizontalCenter; text: number.modelData.t; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
    }
    PlainCard {
        visible: page.rows.length > 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 150
        Text {
            id: listTitle
            x: 20; y: 16; width: parent.width - 40
            text: page.r.skippedTitle || ""
            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
        }
        ListView {
            id: list
            anchors { left: parent.left; right: parent.right; top: listTitle.bottom; bottom: parent.bottom; leftMargin: 20; rightMargin: 20; topMargin: 10; bottomMargin: 6 }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: page.rows
            // A few rows share the room, many scroll
            readonly property real rowHeight: Math.max(Theme.fs(14) + Theme.fs(12.5) + 34, count > 0 ? Math.min(92, height / count) : 60)
            delegate: Item {
                id: row
                required property var modelData
                readonly property var look: VirusLook.fileIcon(modelData.name)
                width: list.width; height: list.rowHeight
                Rectangle { width: parent.width; height: 1; color: VirusLook.line }
                IconBox { id: pic; anchors.verticalCenter: parent.verticalCenter; size: 36; path: row.look.path; hue: row.look.hue }
                TwoLines { anchors { left: pic.right; leftMargin: 14; right: unlock.visible ? unlock.left : parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } one: true; middle: true; title: row.modelData.name; text: row.modelData.why }
                LinkText { id: unlock; visible: row.modelData.can === true; anchors { right: parent.right; rightMargin: list.contentHeight > list.height ? 12 : 0; verticalCenter: parent.verticalCenter } text: qsTr("Unlock and check…"); onClicked: unlockSheet.ask(row.modelData.path, row.modelData.name) }
            }
        }
        ScrollBar { flickable: list; anchors { right: parent.right; rightMargin: 4; top: list.top; topMargin: 4; bottom: list.bottom; bottomMargin: 4 } }
    }
    Belt { visible: page.rows.length === 0 && !!page.r.middle; Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 150; middle: page.r.middle || ""; over: !page.r.again }
    Item { visible: page.rows.length === 0 && !page.r.middle; Layout.fillHeight: true; Layout.fillWidth: true }
    PlainCard {
        visible: !!page.r.onceTitle
        Layout.fillWidth: true
        implicitHeight: Math.max(74, onceWords.implicitHeight + 30)
        IconBox { id: glass; x: 20; anchors.verticalCenter: parent.verticalCenter; size: 44; path: VirusLook.icons.hourglass; hue: VirusLook.blue }
        TwoLines { id: onceWords; anchors { left: glass.right; leftMargin: 16; right: onceButton.left; rightMargin: 16; verticalCenter: parent.verticalCenter } titleSize: 14.5; textSize: 13; title: page.r.onceTitle || ""; text: qsTr("Open it just this once: no internet, none of your files, thrown away when it closes.") }
        PushButton { id: onceButton; anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter } height: 32; text: page.r.onceButton || ""; property string command: "openOnce"; onClicked: Check.openOnce() }
    }
    UnlockSheet { id: unlockSheet; parent: page; anchors.fill: parent }
    buttons: [
        PushButton { height: 32; visible: !!page.r.again; text: qsTr("Check again"); property string command: "again"; onClicked: Check.again() },
        PushButton { height: 32; visible: !!page.r.away; text: qsTr("Security Center"); property string command: "securityCenter"; onClicked: Check.openSettings() },
        PushButton { height: 32; visible: !!page.r.eject; enabled: !Check.busy; text: page.r.eject || ""; property string command: "eject"; onClicked: Check.eject() },
        PushButton {
            id: doneButton
            height: 32; primary: true; text: qsTr("Done"); onClicked: Check.close()
            HoverHandler { id: doneButtonHover }
            HoverTip { target: doneButton; hovered: doneButtonHover.hovered; text: qsTr("Done") + " (Esc)" }
        }
    ]
}
