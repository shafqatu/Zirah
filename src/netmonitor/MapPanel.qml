import QtQuick
import Zirah.Ui
import Zirah.NetworkMonitor

// The map: lines from this computer to the country of each server an app
// talked to, coloured per app (blocked: red dashes, waiting: amber dashes),
// with the legend. With an app chosen, the other apps' lines fade.
Rectangle {
    id: panel
    readonly property var t: Theme.t
    radius: Look.ir
    color: Look.mapBg
    border.width: 1
    border.color: Look.mapBorder
    clip: true

    // The countries, for screen readers
    readonly property string places: {
        const seen = []
        for (const l of Network.links) if (seen.indexOf(l.country) < 0) seen.push(l.country)
        return seen.join(", ")
    }
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Map of where apps connected: lines from this computer to the countries of the servers")
    Accessible.description: places === "" ? qsTr("No lines.") : qsTr("Countries: %1").arg(places)

    component Sample: Item {
        id: sample
        property color ink
        property bool dashed: false
        width: 18; height: 10
        Row {
            visible: sample.dashed
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3
            Repeater { model: 3; delegate: Rectangle { width: 4; height: 2; color: sample.ink } }
        }
        Rectangle { visible: !sample.dashed; anchors.verticalCenter: parent.verticalCenter; width: 18; height: 2; color: sample.ink }
    }
    component Entry: Row {
        id: entry
        property alias ink: mark.ink
        property alias dashed: mark.dashed
        property string label
        spacing: 6
        Sample { id: mark; anchors.verticalCenter: parent.verticalCenter }
        Text {
            text: entry.label
            color: Look.legendInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
    }
    WorldMap {
        id: map
        anchors.fill: parent
        anchors.margins: 1
        links: Network.links
        home: Network.home
        focusKey: Network.selected
        dotColor: Look.dotInk
        homeColor: Look.homeInk
        pinRing: Look.pinRing
        labelColor: Look.labelInk
        haloColor: Look.mapSolid
        blockedColor: Look.blocked
        waitColor: Look.waiting
        lineColor: Look.mono ? Look.monoInk : "transparent"
        homeLabel: qsTr("This computer")
        font.family: panel.t.font
        font.pixelSize: Theme.fs(11)
        keepClear: Qt.rect(legend.x - 4, legend.y - 4, legend.width + 8, legend.height + 8)
    }

    // The legend
    Row {
        id: legend
        x: 12
        anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        spacing: 14
        Entry { ink: Look.legendOk; label: qsTr("Allowed") }
        Entry { ink: Look.blocked; dashed: true; label: qsTr("Blocked") }
        Entry { visible: Network.quiet || Network.anyWaiting; ink: Look.waiting; dashed: true; label: qsTr("Waiting for you") }
        Text {
            text: qsTr("Countries are approximate")
            color: Look.legendInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
    }
}
