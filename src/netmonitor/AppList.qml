import QtQuick
import Zirah.Ui
import Zirah.NetworkMonitor

// The sidebar: Network Monitor itself, then the apps using the network, each
// with its tile, colour on the map, what it did and how fast it goes now.
// Choosing an app shows its sites; choosing it again, or Escape, goes back to
// all apps. Up and Down move through the apps from the keyboard. It sits in
// a floating Panel, which paints the sidebar.
Item {
    id: side
    readonly property var t: Theme.t

    function selectAt(i) {
        if (Network.apps.count === 0) return
        const row = Network.apps.get(Math.max(0, Math.min(Network.apps.count - 1, i)))
        Network.selected = row.key
        list.positionViewAtIndex(Network.apps.indexOf(row.key), ListView.Contain)
    }

    // Clicking the empty part of the list goes back to all apps
    MouseArea { anchors.fill: parent; onClicked: Network.selected = "" }

    // Who this is, as USB Maker's sidebar starts
    Item {
        id: identity
        x: 14; y: 14
        width: parent.width - 28; height: 58
        AppIcon {
            id: appMark
            anchors.verticalCenter: parent.verticalCenter
            appId: "org.zirah.NetworkMonitor"
            size: 42
        }
        Column {
            anchors.left: appMark.right; anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: qsTr("Network Monitor")
                color: side.t.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: qsTr("What talks to the internet")
                color: side.t.sideMuted
                font.family: side.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    Text {
        id: heading
        visible: Network.status === "ok"
        x: 18
        anchors.top: identity.bottom; anchors.topMargin: 14
        text: qsTr("Apps using the network")
        color: side.t.sideMuted
        font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
    }

    Text {
        visible: Network.status === "ok" && Network.appCount === 0
        anchors.top: heading.bottom; anchors.topMargin: 14
        x: 18; width: parent.width - 36
        wrapMode: Text.Wrap
        text: Network.range === "now" ? qsTr("No app is using the network right now.")
            : Network.range === "today" ? qsTr("No app has used the network today.")
                                        : qsTr("No app has used the network this month.")
        color: side.t.sideMuted
        font.family: side.t.font; font.pixelSize: Theme.fs(12.5)
    }

    ListView {
        id: list
        anchors.top: heading.bottom; anchors.topMargin: 8
        anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        x: 10; width: parent.width - 20
        clip: true
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        model: Network.apps
        activeFocusOnTab: true
        readonly property int cursor: Network.selected !== "" ? Network.apps.indexOf(Network.selected) : -1
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Apps using the network")
        Keys.onUpPressed: side.selectAt(cursor < 0 ? Network.apps.count - 1 : cursor - 1)
        Keys.onDownPressed: side.selectAt(cursor < 0 ? 0 : cursor + 1)
        Keys.onEscapePressed: (e) => { e.accepted = Network.selected !== ""; Network.selected = "" }
        Keys.onPressed: (e) => {
            if (e.key === Qt.Key_Home) { side.selectAt(0); e.accepted = true }
            else if (e.key === Qt.Key_End) { side.selectAt(Network.apps.count - 1); e.accepted = true }
        }

        delegate: Rectangle {
            id: row
            required property int index
            required property var model     // the app's row (its colour and state are named like Item's own)
            readonly property bool on: model.key === Network.selected
            readonly property color ink: on ? Look.selFg : side.t.sideText
            width: list.width
            height: 42
            radius: Look.ir
            color: on ? Look.selBg : (rowMouse.containsMouse ? side.t.sideHover : "transparent")
            Accessible.role: Accessible.ListItem
            Accessible.name: model.name + ", " + model.sub + ", " + model.rate
            Accessible.selected: on

            Rectangle {   // keyboard focus on the chosen app, or the first
                visible: list.activeFocus && (row.on || (list.cursor < 0 && row.index === 0))
                anchors.fill: parent
                radius: parent.radius
                color: "transparent"; border.width: 2; border.color: Look.mono ? Look.monoInk : Theme.t.accent
            }
            AppTile {
                x: 8; anchors.verticalCenter: parent.verticalCenter
                size: 28
                letter: row.model.letter; icon: row.model.icon; hasIcon: row.model.hasIcon
                appId: /^(container|project|containers):/.test(row.model.key || "") ? "org.zirah.Lockers" : (row.model.key || "").replace(/^app:/, "")
                light: row.model.light; dark: row.model.dark
            }
            Column {
                x: 46
                anchors.verticalCenter: parent.verticalCenter
                width: rateText.x - x - 8
                spacing: 1
                Row {
                    spacing: 6
                    width: parent.width
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8; height: 8
                        radius: Look.square ? 0 : 4
                        color: row.model.dot === "blocked" ? Look.blocked : row.model.dot === "waiting" ? Look.waiting
                             : row.model.dot === "app" ? (Look.mono ? row.ink : row.model.color)
                                                       : side.t.sideMuted
                        border.width: Look.mono && row.on ? 1 : 0
                        border.color: Look.monoPaper
                    }
                    Text {
                        width: parent.width - 14
                        elide: Text.ElideRight
                        text: row.model.name
                        color: row.ink
                        font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                    }
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: row.model.sub
                    color: row.ink
                    opacity: 0.75
                    font.family: side.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Text {
                id: rateText
                anchors.right: parent.right; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: row.model.rate
                color: row.model.state === "waiting" ? Look.waiting : row.model.state === "blocked" ? Look.blocked : row.ink
                font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
            }
            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: { list.forceActiveFocus(); Network.selected = row.on ? "" : row.model.key }
            }
        }
    }
    ScrollBar { flickable: list; anchors.right: list.right; anchors.top: list.top; anchors.bottom: list.bottom }
}
