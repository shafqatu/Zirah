import QtQuick
import Zirah.Ui
import Zirah.Calendar

// The page's toolbar: ‹ › and Today, what's shown ("30 Nov – 6 Dec 2026",
// "Week 49"), a second time zone when one is on, Day/Week/Month/Agenda, and
// search.
Item {
    id: bar
    property string title: ""
    property string sub: ""
    property string view: "week"
    property string zone: ""           // the second zone's id, "" when off
    property alias searchText: search.text
    signal step(int n)
    signal today()
    signal pickView(string v)
    signal zoneClicked()
    signal searched(string text)
    property var commands: null        // the window's CommandList (the icons' tips)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    height: 54
    function focusSearch() { search.input.forceActiveFocus() }

    Row {
        id: left
        x: 14; anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        IconBtn { icon: "left"; tip: qsTr("Back"); command: "back"; commands: bar.commands; width: 28; height: 28; onClicked: bar.step(-1) }
        IconBtn { icon: "right"; tip: qsTr("Forward"); command: "forward"; commands: bar.commands; width: 28; height: 28; onClicked: bar.step(1) }
        IconBtn { text: qsTr("Today"); command: "today"; commands: bar.commands; keyTip: true; height: 28; fontSize: 12; onClicked: bar.today() }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 8
            // (cut short before the views and the time zone at the right)
            width: Math.max(0, rightTools.x - 16 - left.x - x)
            Text { width: parent.width - parent.leftPadding; elide: Text.ElideRight; text: bar.title; color: bar.c.text; font.family: bar.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
            Text { width: parent.width - parent.leftPadding; elide: Text.ElideRight; text: bar.sub; color: bar.c.muted; font.family: bar.t.font; font.pixelSize: Theme.fs(11) }
        }
    }
    Row {
        id: rightTools
        anchors.right: parent.right; anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        Rectangle {
            visible: bar.zone !== "" && bar.view !== "month" && bar.view !== "agenda"
            anchors.verticalCenter: parent.verticalCenter
            width: zoneRow.implicitWidth + 20; height: 26
            radius: Look.pillR
            readonly property var h: Look.hue("#0891B2")
            color: Look.mono ? "#FFFFFF" : h.soft
            border.width: 1; border.color: Look.mono ? "#000000" : h.line
            Row {
                id: zoneRow
                anchors.centerIn: parent
                spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; path: Look.icons.globe; color: Look.mono ? "#000000" : parent.parent.h.ink }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: Cal.localZoneName + " · " + Cal.cityOf(bar.zone)
                    color: Look.mono ? "#000000" : parent.parent.h.ink
                    font.family: bar.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
            }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: bar.zoneClicked() }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Time zones")
        }
        IconBtn {
            visible: bar.zone === "" && bar.view !== "month" && bar.view !== "agenda"
            anchors.verticalCenter: parent.verticalCenter
            icon: "globe"; tip: qsTr("Show another time zone"); width: 28; height: 28
            command: "zones"; commands: bar.commands
            onClicked: bar.zoneClicked()
        }
        Segmented {
            anchors.verticalCenter: parent.verticalCenter
            options: [{ label: qsTr("Day"), value: "day" }, { label: qsTr("Week"), value: "week" },
                      { label: qsTr("Month"), value: "month" }, { label: qsTr("Agenda"), value: "agenda" }]
            current: bar.view
            itemHeight: 24
            onPicked: (v) => bar.pickView(v)
        }
        Field {
            id: search
            anchors.verticalCenter: parent.verticalCenter
            width: bar.width > 1100 ? 190 : 150; height: 28
            placeholder: qsTr("Search events")
            name: qsTr("Search events")
            input.leftPadding: 18
            onEdited: bar.searched(text)
            onAccepted: bar.searched(text)
            PathIcon { x: 7; anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; path: Look.icons.search; color: bar.c.muted }
        }
    }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
}
