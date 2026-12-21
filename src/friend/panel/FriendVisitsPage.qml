import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Security Center › Help from a friend: the visits of the last 30 days, each
// with its bar and what was opened, changed and sent, and the way back from a
// setting that was changed. Nothing here throws the record away before its
// time: "now delete the list" is what a swindler would ask for. Reached by its
// card in Security Center, by searching, from the window after a visit, and by
// security/visits.
Column {
    id: view
    property var page                        // SecurityPage, for the way back
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var all: FriendVisits.visits
    property string opened: all.length > 0 ? all[0].id : ""

    Component.onCompleted: FriendVisits.refresh()
    Connections {
        target: FriendVisits
        function onSaid(problem) { if (problem !== "" && view.host) view.host.toast(problem) }
    }

    component Words: Text {
        textFormat: Text.PlainText           // names and titles, which the other side may have made up
        color: view.c.text
        font.family: view.t.font; font.pixelSize: Theme.fs(13)
        wrapMode: Text.Wrap
    }

    function length(v) { return v.minutes === 1 ? qsTr("1 minute") : qsTr("%n minutes", "", v.minutes) }
    function sum(v) {
        const s = []
        if (v.used > 0) s.push(v.used === 1 ? qsTr("used your mouse for 1 minute") : qsTr("used your mouse for %n minutes", "", v.used))
        else s.push(qsTr("only looked and pointed"))
        if (v.changes > 0) s.push(v.changes === 1 ? qsTr("1 setting changed") : qsTr("%n settings changed", "", v.changes))
        if (v.files > 0) s.push(v.files === 1 ? qsTr("1 file sent") : qsTr("%n files sent", "", v.files))
        return s.join(" · ")
    }

    NetHead {
        page: view.page
        crumbs: [{ label: qsTr("Security Center"), view: "" }]
        title: qsTr("Help from a friend")
        sub: qsTr("Who helped on this computer in the last 30 days, and what was opened, changed and sent. It’s kept on this computer only.")
        PushButton { text: qsTr("Get help…"); onClicked: FriendVisits.getHelp() }
    }

    // ---- nobody yet ----
    Rectangle {
        visible: view.all.length === 0
        width: parent.width; height: empty.implicitHeight + 44
        radius: view.c.radius; color: view.c.card
        border.width: 1; border.color: view.c.cardBorder
        Column {
            id: empty
            y: 22; width: parent.width
            spacing: 6
            PeopleArt { anchors.horizontalCenter: parent.horizontalCenter; width: Math.min(420, parent.width - 40); height: width * 156 / 560 }
            Item { width: 1; height: 4 }
            Words { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("Nobody has helped you here lately"); font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
            Words {
                x: 30; width: parent.width - 60; horizontalAlignment: Text.AlignHCenter
                text: qsTr("Someone you know can see your screen and point at it, with a code you read to them on the phone. You see everything they do, and one click stops it.")
                color: view.c.muted; font.pixelSize: Theme.fs(12.5)
            }
        }
    }

    // ---- the visits, newest first ----
    Repeater {
        model: view.all
        delegate: Rectangle {
            id: one
            required property var modelData
            readonly property bool open: view.opened === modelData.id
            function turn() { view.opened = open ? "" : modelData.id }
            width: view.width
            height: head.height + (open ? more.height + 20 : 0)
            radius: view.c.radius; color: view.c.card
            border.width: 1; border.color: view.c.cardBorder
            clip: true
            Behavior on height { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutCubic } }
            Item {
                id: head
                width: parent.width; height: Math.max(66, texts.implicitHeight + 24)
                activeFocusOnTab: true
                Keys.onReturnPressed: one.turn()
                Keys.onSpacePressed: one.turn()
                Accessible.role: Accessible.Button
                Accessible.name: one.modelData.name + ", " + day.text + ", " + did.text
                Accessible.description: one.open ? qsTr("Close the details") : qsTr("What happened")
                Accessible.onPressAction: one.turn()
                Rectangle { anchors.fill: parent; anchors.margins: 1; radius: view.c.radius; color: headMouse.containsMouse || head.activeFocus ? view.c.hover : "transparent" }
                Rectangle {
                    id: face
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    width: 38; height: 38; radius: view.c.square ? 0 : 19
                    color: FriendLook.mono ? FriendLook.paper : FriendLook.samFill
                    border.width: FriendLook.mono ? 1.5 : 0; border.color: FriendLook.ink
                    Words { anchors.centerIn: parent; text: Array.from(one.modelData.name)[0].toUpperCase(); color: FriendLook.mono ? FriendLook.ink : FriendLook.onFill; font.pixelSize: 17; font.weight: Font.Bold }
                }
                Column {
                    id: texts
                    anchors { left: face.right; leftMargin: 13; right: chevron.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 2
                    Item {
                        width: parent.width; height: who.implicitHeight
                        Words { id: who; width: Math.min(implicitWidth, parent.width * 0.5); text: one.modelData.name; wrapMode: Text.NoWrap; elide: Text.ElideRight; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        Words {
                            id: day
                            anchors { left: who.right; leftMargin: 10; right: parent.right; baseline: who.baseline }
                            text: qsTr("%1, %2").arg(one.modelData.day).arg(one.modelData.clock) + " · " + view.length(one.modelData)
                            wrapMode: Text.NoWrap; elide: Text.ElideRight
                            color: view.c.muted; font.pixelSize: Theme.fs(12.5)
                        }
                    }
                    Words { id: did; width: parent.width; text: view.sum(one.modelData); color: view.c.muted; font.pixelSize: Theme.fs(12.5) }
                }
                PathIcon {
                    id: chevron
                    anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                    path: "M6 9l6 6 6-6"; size: 14; lineWidth: 2.2; color: view.c.muted
                    rotation: one.open ? 180 : 0
                    Behavior on rotation { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durFast } }
                }
                MouseArea { id: headMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: one.turn() }
            }
            Loader {
                id: more
                x: 20; y: head.height + 4
                width: parent.width - 40; height: item ? item.implicitHeight : 0
                active: one.open
                sourceComponent: Column {
                    id: details
                    spacing: 12
                    Words {
                        width: parent.width
                        text: (one.modelData.near ? qsTr("On the same network.") : qsTr("From another home, straight to this computer."))
                              + " " + (one.modelData.window ? qsTr("Only the window “%1” was shown.").arg(one.modelData.window) : qsTr("The whole screen was shown, without your passwords."))
                        color: view.c.muted; font.pixelSize: Theme.fs(12.5)
                    }
                    VisitBar { width: parent.width; visit: one.modelData }
                    Column {
                        width: parent.width
                        Repeater {
                            model: one.modelData.rows
                            delegate: Item {
                                id: row
                                required property var modelData
                                width: details.width; height: Math.max(48, what.implicitHeight + 18)
                                Rectangle { width: parent.width; height: 1; color: view.c.divider }
                                Words { id: at; width: Math.max(42, implicitWidth); anchors.verticalCenter: parent.verticalCenter; text: row.modelData.at; color: view.c.muted; font.pixelSize: Theme.fs(12) }
                                Rectangle {
                                    id: box
                                    readonly property var h: FriendLook.hue(row.modelData.note ? FriendLook.green : row.modelData.who === "friend" ? FriendLook.teal : FriendLook.blue)
                                    anchors { left: at.right; leftMargin: 12; verticalCenter: parent.verticalCenter }
                                    width: 30; height: 30; radius: FriendLook.boxR
                                    color: h.soft
                                    border.width: FriendLook.mono ? 1 : 0; border.color: FriendLook.ink
                                    PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.2; color: box.h.ink
                                               path: row.modelData.note ? FriendLook.icons.key : row.modelData.changed ? FriendLook.icons.hand : row.modelData.who === "friend" ? FriendLook.icons.file : FriendLook.icons.display }
                                }
                                Words { id: what; anchors { left: box.right; leftMargin: 13; right: end.left; rightMargin: 12; verticalCenter: parent.verticalCenter } text: row.modelData.text }
                                Item {
                                    id: end
                                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                    width: back.visible ? back.implicitWidth : said.implicitWidth; height: 24
                                    PushButton { id: back; visible: row.modelData.back === true; anchors.verticalCenter: parent.verticalCenter; fontSize: 12; text: qsTr("Change back"); onClicked: FriendVisits.putBack(one.modelData.id, row.modelData.n) }
                                    Words { id: said; visible: !back.visible; anchors.verticalCenter: parent.verticalCenter; text: row.modelData.wasBack ? qsTr("Changed back") : row.modelData.note || ""; color: view.c.muted; font.pixelSize: Theme.fs(12) }
                                }
                            }
                        }
                    }
                    Words { visible: one.modelData.rows.length === 0; width: parent.width; text: qsTr("Nothing was opened, changed or sent."); color: view.c.muted }
                    Item { width: 1; height: 1 }
                }
            }
        }
    }
    Words {
        visible: view.all.length > 0
        width: parent.width
        text: qsTr("Every visit is kept for 30 days, then it goes by itself. What was on your screen isn’t written down, and neither is anything you typed.")
        color: view.c.muted; font.pixelSize: Theme.fs(12)
    }
}
