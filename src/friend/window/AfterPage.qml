import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// Afterwards: how long the friend was here, what they did, and the way back
// from a setting they changed.
PageBody {
    id: page
    readonly property var v: Asked.after
    readonly property string who: v.name || Asked.friendName || qsTr("Your friend")
    readonly property var rows: v.rows ?? []
    readonly property bool tight: width < 940       // a small window: the numbers leave room for the words
    note: qsTr("Kept for 30 days, on this computer only.")
    onEnterPressed: Asked.close()

    ProfCard {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.max(150, implicitWords + 28)
        indent: page.tight ? 14 : 28
        picture: page.tight ? 100 : 138
        numbersApart: page.tight ? 10 : 24
        move: "happy"
        title: qsTr("%1 has gone").arg(page.who)
        text: qsTr("The code is dead. Nobody sees your screen.")
        Repeater {
            model: [{ n: qsTr("%1 min").arg(Say.number(page.v.minutes ?? 0)), text: qsTr("%1 was here").arg(page.who) },
                    { n: qsTr("%1 min").arg(Say.number(page.v.used ?? 0)), text: qsTr("used your mouse") },
                    { n: Say.number(page.v.changes ?? 0), text: page.v.changes === 1 ? qsTr("setting changed") : qsTr("settings changed") },
                    { n: Say.number(page.v.files ?? 0), text: page.v.files === 1 ? qsTr("file sent") : qsTr("files sent") }]
            delegate: Column {
                id: big
                required property var modelData
                width: page.tight ? 78 : Math.max(88, Math.min(124, Math.max(figureRoom.advanceWidth, labelRoom.advanceWidth) + 2))
                spacing: 1
                TextMetrics { id: figureRoom; font: figure.font; text: big.modelData.n }
                TextMetrics { id: labelRoom; font: label.font; text: big.modelData.text }
                Text { id: figure; anchors.horizontalCenter: parent.horizontalCenter; text: big.modelData.n; color: FriendLook.samInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(page.tight ? 18 : 24); font.weight: Font.Bold }
                Text { id: label; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: big.modelData.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
    }
    PlainCard {
        Layout.fillWidth: true
        implicitHeight: visit.implicitHeight + 32
        Column {
            id: visit
            x: 20; y: 16; width: parent.width - 40
            spacing: 12
            Text { text: qsTr("The visit"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            VisitBar { width: parent.width; visit: page.v }
        }
    }
    PlainCard {
        Layout.fillWidth: true; Layout.fillHeight: true
        Layout.minimumHeight: 120
        ListView {
            id: list
            anchors { fill: parent; leftMargin: 20; rightMargin: 20; topMargin: 4; bottomMargin: 4 }
            readonly property real tall: Math.max(50, Math.min(82, height / Math.max(1, count)))
            model: page.rows
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height + 1
            activeFocusOnTab: interactive
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                readonly property bool friend: modelData.who === "friend"
                width: list.width
                height: Math.max(list.tall, words.implicitHeight + 16)
                Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: FriendLook.line }
                RowLayout {
                    anchors.fill: parent
                    spacing: 15
                    Text { Layout.preferredWidth: Math.max(42, implicitWidth); text: row.modelData.at; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                    IconBox {
                        Layout.preferredWidth: 34; Layout.preferredHeight: 34
                        size: 34
                        path: row.modelData.note ? FriendLook.icons.key : row.modelData.changed ? FriendLook.icons.hand : row.modelData.file ? FriendLook.icons.file : FriendLook.icons.display
                        hue: row.modelData.note ? FriendLook.green : row.friend ? FriendLook.teal : FriendLook.blue
                    }
                    Text { id: words; Layout.fillWidth: true; text: row.modelData.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14) }
                    LinkText { visible: row.modelData.back === true; text: qsTr("Change back"); onClicked: Asked.putBack(row.modelData.n) }
                    Text {
                        visible: text !== "" && row.modelData.back !== true
                        text: row.modelData.wasBack ? qsTr("Changed back") : row.modelData.note || ""
                        textFormat: Text.PlainText
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }
            WheelHandler {
                enabled: list.interactive
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (e) => list.contentY = Math.max(0, Math.min(list.contentHeight - list.height, list.contentY - (e.pixelDelta.y || e.angleDelta.y / 2)))
            }
        }
        Text {
            visible: page.rows.length === 0
            anchors.centerIn: parent
            width: parent.width - 60
            horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; textFormat: Text.PlainText
            text: qsTr("Nothing was opened, changed or sent.")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
        }
        ScrollBar { flickable: list; visible: list.interactive; anchors { right: parent.right; rightMargin: 4; top: parent.top; bottom: parent.bottom; topMargin: 6; bottomMargin: 6 } }
    }
    buttons: [
        PushButton { text: qsTr("See all in Security Center"); property string command: "pastVisits"; onClicked: Asked.openSecurity() },
        PushButton { primary: true; text: qsTr("Done"); onClicked: Asked.close() }
    ]
}
