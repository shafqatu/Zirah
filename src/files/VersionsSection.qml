import QtQuick
import Zirah.Ui
import Zirah.Files

// The details pane's "Older versions": the last three, with what's gone since,
// and all of them a click away. Only there when the file has some.
Column {
    id: section
    property string path: ""            // "" asks nothing
    signal opened(string key)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property var last: {
        const list = []
        for (let i = old.count - 1; i >= 0 && list.length < 3; --i) list.push(old.entries[i])
        return list
    }
    visible: old.count > 0
    height: visible ? implicitHeight : 0
    spacing: 0

    OlderVersions { id: old; peek: true; path: section.path }

    Item { width: 1; height: 18 }
    Rectangle { width: parent.width; height: 1; color: section.mono ? section.t.sideText : section.c.divider }
    Item { width: 1; height: 12 }
    Text {
        bottomPadding: 4
        text: qsTr("Older versions")
        color: section.t.sideMuted
        font.family: section.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
        font.letterSpacing: 0.2
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    Repeater {
        model: section.last
        delegate: Rectangle {
            id: row
            required property var modelData
            x: -6
            width: section.width + 12; height: Math.max(44, lines.implicitHeight + 8)
            radius: section.t.appRadius === 0 ? 0 : 7
            color: mouse.containsMouse || activeFocus ? section.t.sideHover : "transparent"
            activeFocusOnTab: true
            Keys.onReturnPressed: section.opened(modelData.key)
            Keys.onSpacePressed: section.opened(modelData.key)
            Accessible.role: Accessible.Button
            Accessible.name: modelData.when + ". " + (old.briefs[modelData.key] || "")
            LittlePage { x: 6; anchors.verticalCenter: parent.verticalCenter; width: 26; height: 33; source: old.pageSource(row.modelData) }
            Column {
                id: lines
                x: 42; width: parent.width - x - 6
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: row.modelData.day + ", " + row.modelData.clock
                    color: section.t.sideText; font.family: section.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: old.briefs[row.modelData.key] || " "
                    color: section.t.sideMuted; font.family: section.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: section.opened(row.modelData.key) }
        }
    }
    Item { width: 1; height: 8 }
    PushButton { width: parent.width; height: 32; text: old.count === 1 ? qsTr("Compare") : qsTr("See all %1").arg(old.count); onClicked: section.opened("") }
}
