import QtQuick
import Zirah.Ui
import Zirah.Downloads

// One download in the list: its tile, name and tag, the bar of pieces, the
// line under it, speed and time left, and one button (pause, resume, start
// now, show in Files, or what happened). Another app's download (an app in
// a Linux box, or a store app, does it itself) has that app's icon on the
// file's corner, its name as the tag, and its home where the time left goes.
Item {
    id: row
    required property string id
    required property string name
    required property string kind
    required property string tag
    required property string tagTone
    required property string sub
    required property string speed
    required property string timeLeft
    required property string leftTone
    required property var regions
    required property bool hasBar
    required property string barTone
    required property string action
    required property string actionLabel
    required property bool watched
    required property string appName
    required property string appIcon
    required property string appBadge
    required property string appHue
    property bool selected: false
    property var toneColor: function (t) { return Theme.c.text }
    signal clicked()
    signal doubleClicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    width: ListView.view ? ListView.view.width : 400
    height: 58 + (hasBar ? 11 : 0)

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 1; anchors.bottomMargin: 1
        radius: row.c.itemRadius
        color: row.selected ? (row.c.mono ? row.c.bg : Qt.rgba(Qt.color(row.c.accent).r, Qt.color(row.c.accent).g, Qt.color(row.c.accent).b, Theme.dark ? 0.22 : 0.08))
                            : (mouse.containsMouse ? row.c.hover : "transparent")
        border.width: row.selected ? (row.c.mono ? 2 : 1) : 0
        border.color: row.c.mono ? row.c.text : Qt.rgba(Qt.color(row.c.accent).r, Qt.color(row.c.accent).g, Qt.color(row.c.accent).b, 0.4)
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: row.clicked()
        onDoubleClicked: row.doubleClicked()
    }

    FileTile {
        id: tile
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        kind: row.kind
    }
    // Another app's download: that app, on the file's corner
    Rectangle {
        id: appBadge
        visible: row.watched
        x: tile.x + tile.width - 15; y: tile.y + tile.height - 15
        width: 23; height: 23
        radius: row.t.appRadius === 0 ? 0 : 7
        color: row.t.popSolid
        AppIcon {
            anchors.centerIn: parent
            size: 19
            radius: row.t.appRadius === 0 ? 0 : 5
            appId: row.appName
            icon: row.appIcon
        }
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Downloaded by %1").arg(row.appName)
        HoverHandler { id: badgeHover }
        HoverTip { target: appBadge; hovered: badgeHover.hovered; text: appBadge.Accessible.name }
    }
    Column {
        anchors.left: tile.right; anchors.leftMargin: 12
        anchors.right: right.left; anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 5
        Row {
            width: parent.width
            spacing: 10
            Text {
                id: nameText
                width: Math.min(implicitWidth, Math.max(60, parent.width - tagText.implicitWidth - 10))
                text: row.name
                elide: Text.ElideMiddle
                color: row.c.text
                font.family: row.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Text {
                id: tagText
                anchors.baseline: nameText.baseline
                // (the name keeps 60 of a narrow row; the tag is cut short after it)
                width: Math.max(0, Math.min(implicitWidth, parent.width - nameText.width - 10))
                elide: Text.ElideRight
                text: row.tag
                color: row.toneColor(row.tagTone)
                font.family: row.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
        }
        Lanes {
            visible: row.hasBar
            width: parent.width
            fractions: row.regions
            fill: row.toneColor(row.barTone === "warn" ? "warnFill" : (row.barTone === "ok" ? "okFill" : "runFill"))
        }
        Text {
            width: parent.width
            text: row.sub
            elide: Text.ElideRight
            color: row.c.muted
            font.family: row.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
    Column {
        id: right
        anchors.right: button.left; anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 118
        spacing: 2
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignRight
            text: row.speed
            visible: text !== ""
            color: row.c.text
            font.family: row.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignRight
            text: row.timeLeft
            elide: Text.ElideLeft
            color: row.toneColor(row.leftTone)
            font.family: row.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
    Rectangle {
        id: button
        visible: row.action !== "none"
        anchors.right: parent.right; anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 28; height: 28
        radius: Math.min(row.t.pRadius, 7)
        color: buttonMouse.containsMouse ? row.c.hover : "transparent"
        border.width: 1
        border.color: row.c.mono ? row.c.text : row.c.divider
        Accessible.role: Accessible.Button
        Accessible.name: row.actionLabel
        Glyph {
            anchors.centerIn: parent
            size: 14
            lineWidth: 2.4
            color: row.c.text
            name: ({ "pause": "pause", "resume": "play", "start": "play", "show": "folder", "problem": "warn" })[row.action] || "pause"
        }
        MouseArea {
            id: buttonMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: Downloads.act(row.id, row.action)
        }
        // What it does, after a short hover ("Pause ubuntu.iso"): it acts on its own row
        HoverTip { target: button; hovered: buttonMouse.containsMouse; text: row.actionLabel }
    }
}
