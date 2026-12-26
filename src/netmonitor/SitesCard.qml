import QtQuick
import Zirah.Ui
import Zirah.NetworkMonitor

// The chosen app's sites: the site (with a lock when the connection is
// encrypted), the company behind it, its country, what kind of connection,
// how much it used and the answer it got. Clicking a site, or Enter, opens
// "What is this?" for it.
Rectangle {
    id: card
    property string openKey: ""            // the site whose "What is this?" is open
    signal siteChosen(var site, bool fromKeyboard)
    signal closeAsked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property real rowHeight: Math.max(30, Theme.fs(12) + 18)
    readonly property real wanted: 10 + header.height + Math.max(1, Network.sites.count) * rowHeight + 10
    readonly property alias list: rows
    radius: Look.ir
    color: c.card
    border.width: 1
    border.color: c.cardBorder

    // The board's columns: 2.3fr 1.3fr 1.1fr 0.9fr 0.7fr 1.6fr, 10 apart. The
    // answer gets the room its longest text needs, from the site's column.
    readonly property var fractions: [2.3, 1.3, 1.1, 0.9, 0.7, 1.6]
    readonly property real inner: width - 28
    readonly property real unit: (inner - 50) / 7.9
    TextMetrics {
        id: answerMetrics
        font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        text: Network.selectedApp.longestAnswer || ""
    }
    readonly property real answerExtra: Math.max(0, Math.min(answerMetrics.advanceWidth + 4 - fractions[5] * unit,
                                                             fractions[0] * unit * 0.4))
    readonly property var widths: [fractions[0] * unit - answerExtra, fractions[1] * unit, fractions[2] * unit,
                                   fractions[3] * unit, fractions[4] * unit, fractions[5] * unit + answerExtra]
    function colX(i) {
        let x = 0
        for (let k = 0; k < i; ++k) x += widths[k] + 10
        return x
    }
    function colW(i) { return widths[i] }
    component Cell: Text {
        property int column
        x: card.colX(column); width: card.colW(column)
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        elide: Text.ElideRight
        color: card.c.text
        font.family: card.t.font; font.pixelSize: Theme.fs(12)
    }
    readonly property var lockShut: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"
    readonly property var lockOpen: "M4 11h12v9H4z M13 11V7.5a3.5 3.5 0 0 1 7 0V9"

    Item {
        id: header
        x: 14; y: 10
        width: card.inner; height: Theme.fs(11) + 10
        Repeater {
            model: [qsTr("%1 talked to").arg(Network.selectedApp.name || ""), qsTr("Company"), qsTr("Country"), qsTr("Kind"),
                    Network.range === "month" ? qsTr("This month") : qsTr("Today"), qsTr("Answer")]
            delegate: Text {
                required property string modelData
                required property int index
                x: card.colX(index); width: card.colW(index)
                y: 2
                elide: Text.ElideRight
                text: modelData
                color: card.c.muted
                font.family: card.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }

    Text {
        visible: Network.sites.count === 0
        x: 14; y: header.y + header.height + 6
        width: card.inner
        wrapMode: Text.Wrap
        text: qsTr("%1 didn’t talk to any site in this time.").arg(Network.selectedApp.name || "")
        color: card.c.muted
        font.family: card.t.font; font.pixelSize: Theme.fs(12)
    }

    ListView {
        id: rows
        x: 14
        anchors.top: header.bottom
        anchors.bottom: parent.bottom; anchors.bottomMargin: 8
        width: card.inner
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: Network.sites
        activeFocusOnTab: true
        keyNavigationEnabled: true
        highlightFollowsCurrentItem: false
        currentIndex: -1
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Sites %1 talked to").arg(Network.selectedApp.name || "")
        onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
        Keys.onReturnPressed: if (currentItem) card.siteChosen(Network.sites.get(currentIndex), true)
        Keys.onEnterPressed: if (currentItem) card.siteChosen(Network.sites.get(currentIndex), true)
        Keys.onSpacePressed: if (currentItem) card.siteChosen(Network.sites.get(currentIndex), true)
        Keys.onEscapePressed: (e) => { if (card.openKey !== "") card.closeAsked(); else e.accepted = false }

        delegate: Item {
            id: site
            required property int index
            required property var model
            readonly property bool marked: model.key === card.openKey
            width: rows.width
            height: card.rowHeight
            Accessible.role: Accessible.ListItem
            Accessible.name: [model.label, model.company, model.country, model.kind,
                              model.secure ? qsTr("encrypted") : qsTr("not encrypted"), model.data, model.answer].join(", ")
            Accessible.selected: ListView.isCurrentItem

            Rectangle {
                anchors.fill: parent
                color: site.marked ? Look.rowMark : (siteMouse.containsMouse ? card.c.hover : "transparent")
            }
            Rectangle { width: parent.width; height: 1; color: Look.line }
            Rectangle {   // keyboard focus
                visible: rows.activeFocus && site.ListView.isCurrentItem
                anchors.fill: parent; anchors.topMargin: 1
                color: "transparent"; border.width: 2; border.color: Look.link
                radius: Look.square ? 0 : 4
            }
            Row {
                x: card.colX(0); width: card.colW(0)
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                PathIcon {
                    id: lockIcon
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12; lineWidth: 2.2
                    path: site.model.secure ? card.lockShut : card.lockOpen
                    color: card.c.muted
                    Accessible.role: Accessible.Graphic
                    Accessible.name: site.model.secure ? qsTr("Encrypted") : qsTr("Not encrypted")
                }
                Text {
                    width: parent.width - 18
                    elide: Text.ElideMiddle
                    text: site.model.label
                    color: card.c.text
                    font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                }
            }
            Cell { column: 1; text: site.model.company }
            Cell { column: 2; text: site.model.country }
            Cell { column: 3; text: site.model.kind }
            Cell { column: 4; text: site.model.data }
            Cell {
                column: 5
                text: site.model.answer
                color: site.model.tone === "bad" ? Look.bad : site.model.tone === "wait" ? Look.warn : Look.ok
                font.weight: Font.DemiBold
            }
            MouseArea {
                id: siteMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    rows.currentIndex = site.index
                    rows.forceActiveFocus()
                    if (site.marked) card.closeAsked()
                    else card.siteChosen(Network.sites.get(site.index), false)
                }
            }
            // The lock: whether the connection is encrypted (the row's own mouse, over the lock)
            HoverTip {
                target: lockIcon
                hovered: siteMouse.containsMouse && lockIcon.contains(lockIcon.mapFromItem(siteMouse, siteMouse.mouseX, siteMouse.mouseY))
                text: site.model.secure ? qsTr("Encrypted") : qsTr("Not encrypted")
            }
        }
    }
    ScrollBar { flickable: rows; anchors.right: parent.right; anchors.rightMargin: 2; anchors.top: rows.top; anchors.bottom: rows.bottom }
}
