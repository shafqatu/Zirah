import QtQuick
import Zirah.Ui
import Zirah.NetworkMonitor

// Below the map with no app chosen: the blocklists (for every app) and where
// the map's countries come from, with clearing the history.
Item {
    id: cards
    signal clearAsked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    implicitHeight: Math.max(lists.implicitHeight, about.implicitHeight)

    component Card: Rectangle {
        radius: Look.ir
        color: Theme.c.card
        border.width: 1
        border.color: Theme.c.cardBorder
    }

    Card {
        id: lists
        width: (cards.width - 12) / 2
        height: cards.height
        implicitHeight: listColumn.implicitHeight + 24
        // (its words scroll inside the card when the window is too short for them:
        // a small screen at 150 %, 900 × 540)
        Flickable {
            id: listFlick
            anchors.fill: parent; anchors.margins: 1
            contentWidth: width
            contentHeight: listColumn.implicitHeight + 22
            clip: contentHeight > height + 0.5
            interactive: contentHeight > height + 0.5
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: listColumn
                x: 14; y: 12
                width: listFlick.width - 28
                spacing: 4
                Text {
                    text: qsTr("Blocklists, for every app")
                    color: cards.c.text
                    font.family: cards.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Text {
                    visible: Network.blocklists.length === 0
                    width: parent.width
                    wrapMode: Text.Wrap
                    topPadding: 4
                    text: qsTr("The security service didn’t say which blocklists it has.")
                    color: cards.c.muted
                    font.family: cards.t.font; font.pixelSize: Theme.fs(12)
                }
                Repeater {
                    model: Network.blocklists
                    delegate: Item {
                        id: listRow
                        required property var modelData
                        required property int index
                        width: listColumn.width
                        height: Math.max(listText.implicitHeight, 20) + 12
                        opacity: modelData.installed ? 1 : 0.55
                        Rectangle { visible: listRow.index > 0; width: parent.width; height: 1; color: Look.line }
                        Column {
                            id: listText
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - toggle.width - 10
                            spacing: 1
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: listRow.modelData.name
                                color: cards.c.text
                                font.family: cards.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: listRow.modelData.sub
                                color: cards.c.muted
                                font.family: cards.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                        NetSwitch {
                            id: toggle
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            width: 34; height: 20; knob: 16
                            onColor: Look.listOn
                            checked: listRow.modelData.on && listRow.modelData.installed
                            enabled: listRow.modelData.installed
                            name: listRow.modelData.name
                            onToggled: (on) => Network.setBlocklist(listRow.modelData.id, on)
                        }
                    }
                }
            }
        }
        ScrollBar { flickable: listFlick; anchors.right: parent.right; anchors.rightMargin: 2; anchors.top: parent.top; anchors.bottom: parent.bottom }
    }

    Card {
        id: about
        x: lists.width + 12
        width: cards.width - x
        height: cards.height
        implicitHeight: aboutColumn.implicitHeight + 24
        // (its words scroll inside the card when the window is too short for them:
        // a small screen at 150 %, 900 × 540)
        Flickable {
            id: aboutFlick
            anchors.fill: parent; anchors.margins: 1
            contentWidth: width
            contentHeight: aboutColumn.implicitHeight + 22
            clip: contentHeight > height + 0.5
            interactive: contentHeight > height + 0.5
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: aboutColumn
                x: 14; y: 12
                width: aboutFlick.width - 28
                spacing: 6
                Text {
                    text: qsTr("Where this comes from")
                    color: cards.c.text
                    font.family: cards.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    lineHeight: 1.2
                    text: qsTr("Each line runs from this computer to the country of a server an app talked to. Countries come from a list that arrives with Zirah updates and is read on this computer only. Big companies often answer from a copy of their servers near you, so a line shows roughly where, not exactly.")
                    color: cards.c.text
                    font.family: cards.t.font; font.pixelSize: Theme.fs(12)
                }
                Flow {
                    width: parent.width
                    spacing: 4
                    Text {
                        text: qsTr("Everything here stays on this computer for 30 days, then it’s deleted.")
                        width: Math.min(implicitWidth, parent.width)
                        wrapMode: Text.Wrap
                        lineHeight: 1.2
                        color: cards.c.muted
                        font.family: cards.t.font; font.pixelSize: Theme.fs(12)
                    }
                    LinkText {
                        text: qsTr("Clear it any time.")
                        lineHeight: 1.2
                        onActivated: cards.clearAsked()
                    }
                }
            }
        }
        ScrollBar { flickable: aboutFlick; anchors.right: parent.right; anchors.rightMargin: 2; anchors.top: parent.top; anchors.bottom: parent.bottom }
    }
}
