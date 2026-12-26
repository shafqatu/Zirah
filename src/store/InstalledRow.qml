import QtQuick
import Zirah.Ui
import Zirah.Store

// One installed app (or the shared runtimes): icon, name and labels, maker
// and version, a bar for its size against the biggest, the size, when it
// last changed, and its menu.
Item {
    id: item
    property var row: ({})
    property bool first: false
    property bool shared: false
    signal more(var button)
    signal open()
    readonly property var t: Theme.t
    readonly property var job: Store.jobs[row.id || ""]
    height: 48

    Rectangle { visible: !item.first; width: parent.width; height: 1; color: Look.line }
    Rectangle { anchors.fill: parent; anchors.topMargin: 1; color: hover.containsMouse && !item.shared ? Look.accentSoft : "transparent" }
    Accessible.role: Accessible.ListItem
    Accessible.name: (item.row.name || item.row.id || "") + (item.shared ? ", " + qsTr("shared") : "")
    Accessible.onPressAction: if (!item.shared) item.open()
    MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true; enabled: !item.shared; cursorShape: Qt.PointingHandCursor; onClicked: item.open() }

    AppTile {
        id: icon
        visible: !item.shared
        x: 14; anchors.verticalCenter: parent.verticalCenter
        size: 28; icon: item.row.icon || ""; appId: item.row.id || ""; name: item.row.name || ""
    }
    Rectangle {
        visible: item.shared
        x: 14; anchors.verticalCenter: parent.verticalCenter
        width: 28; height: 28; radius: Look.square ? 0 : 7
        color: Look.mono ? "transparent" : (Look.dark ? Qt.rgba(1, 1, 1, 0.08) : "#E2E8F0")
        border.width: Look.mono ? 1 : 0; border.color: Look.ink
        PathIcon { anchors.centerIn: parent; path: Look.icons.layers; size: 16; lineWidth: 2.1; color: Theme.c.muted }
    }
    Column {
        x: 54; anchors.verticalCenter: parent.verticalCenter
        width: parent.width * 0.42 - 54
        spacing: 1
        Row {
            spacing: 6
            Text { text: item.row.name || ""; color: Theme.c.text; font.family: item.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; elide: Text.ElideRight }
            Label { visible: !!item.row.proprietary; kind: "prop"; fontSize: 9.5 }
            Label { visible: !!item.row.community && !item.shared; kind: "community"; fontSize: 9.5 }
        }
        Text {
            width: parent.width; elide: Text.ElideRight
            text: item.shared ? (item.row.sub || "") : [item.row.developer, item.row.version].filter(x => !!x).join(" · ")
            color: Theme.c.muted; font.family: item.t.font; font.pixelSize: Theme.fs(11)
        }
    }
    ProgressLine {
        x: parent.width * 0.42; anchors.verticalCenter: parent.verticalCenter
        width: parent.width * 0.26
        height: 5
        value: item.job ? item.job.progress : (item.row.pct || 0) * 100
        fill: item.job ? Look.accentFill : (Look.mono ? "#000000" : (item.shared ? "#94A3B8" : Look.hueOf(item.row.id || "")))
    }
    Text {
        id: sizeText
        x: parent.width * 0.70; anchors.verticalCenter: parent.verticalCenter
        width: 70; horizontalAlignment: Text.AlignRight
        text: item.row.sizeText || ""
        color: Theme.c.text; font.family: item.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
    }
    Text {
        anchors.left: sizeText.right; anchors.leftMargin: 14
        anchors.right: moreButton.left; anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        elide: Text.ElideRight
        text: item.job ? item.job.status : (item.row.held ? qsTr("Kept at this version") : (item.row.whenText || ""))
        color: Theme.c.muted; font.family: item.t.font; font.pixelSize: Theme.fs(11)
    }
    Rectangle {
        id: moreButton
        visible: !item.shared && !(item.job && item.job.outside)
        anchors.right: parent.right; anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 28; height: 24
        radius: Look.square ? 0 : 6
        color: moreMouse.containsMouse ? Look.accentSoft : (Look.mono ? "#FFFFFF" : (Look.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(1, 1, 1, 0.8)))
        border.width: 1; border.color: Look.cardBorder
        PathIcon { anchors.centerIn: parent; path: Look.icons.more; size: 16; lineWidth: 2.8; color: Theme.c.text }
        MouseArea { id: moreMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: item.more(moreButton) }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("More for %1").arg(item.row.name || "")
        HoverTip { target: moreButton; hovered: moreMouse.containsMouse; text: qsTr("More") }
    }
}
