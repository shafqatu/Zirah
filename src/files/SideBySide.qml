import QtQuick
import Zirah.Ui
import Zirah.Files

// Side by side (F3): two places, each a panel of its own, and between them the
// two buttons that copy what's ticked on one side to the other. Made for this
// computer and a server, and as good for a stick or any two folders. What each
// file is next to the other side's (new, newer, the same) comes from
// FolderCompare; a copy asks first about what's there already (ReplaceDialog),
// and its progress runs along the foot of both.
Item {
    id: sides
    required property var host
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property alias leftPane: leftSide
    readonly property alias rightPane: rightSide
    property SideFolder now: leftSide       // the one the keyboard is in
    property SideFolder asking: null        // the one that waits for a server or a drive to open
    // Both show the same kinds of things, in the same order, so they can be compared by eye
    property string sortKey: "name"
    property bool sortDescending: false
    property bool showHidden: false

    /** Begin with the folder the window is at: a server goes on the right, the rest on the left */
    function begin(path) {
        const at = path.startsWith("/") && path !== FileOps.trashPath ? path : FileOps.homePath
        if (at === leftSide.path || at === rightSide.path) { now = at === rightSide.path ? rightSide : leftSide; now.choosing = false }
        else if (FileOps.sideOf(at).kind === "server") {
            rightSide.show(at)
            if (!leftSide.path) leftSide.show(FileOps.homePath)
            now = leftSide
        } else { leftSide.show(at); now = leftSide }
        leftSide.refresh()
        if (rightSide.path) rightSide.refresh()
        takeFocus()
    }
    /** The folder to go on with in one panel */
    readonly property string lastPath: now && now.open ? now.path : leftSide.path
    function takeFocus() { now.takeFocus() }
    function turnTo(side) { now = side; side.takeFocus() }
    /** A server or a drive that was asked for is open */
    function opened(path) {
        const side = asking || (now === leftSide ? rightSide : now)
        asking = null
        side.openPlace(path)
    }
    function closed(path) {
        for (const s of [leftSide, rightSide]) if (s.path === path || s.path.startsWith(path + "/")) s.choosing = true
    }
    function send(from, moving) {
        const to = from.other
        if (!from.open || !to.open || !from.selection.length || from.path === to.path) return
        const list = from.selection
        const why = moving ? FileOps.moveTo(list, to.path) : FileOps.copyTo(list, to.path)
        if (why) { host.toast(why); return }
        // They're on their way; if they aren't sent after all, they're ticked again (notSent)
        from.setSelection([])
    }
    function run(id) { now.run(id) }
    Connections {
        target: FileOps
        function onDone() { leftSide.refresh(); if (rightSide.path) rightSide.refresh() }
        function onNotSent(paths) { leftSide.chooseAgain(paths); rightSide.chooseAgain(paths) }
        function onDrivesChanged() { for (const s of [leftSide, rightSide]) if (s.open && s.info.kind !== "server") s.look() }
    }

    FolderCompare {
        id: compared
        left: leftSide.folder
        right: rightSide.folder
        paused: FileOps.busy
    }

    // On a backdrop with light words (Gel), what's laid on it stays dark enough to read them
    readonly property bool lightWords: { const w = Qt.color(t.winText); return 0.3 * w.r + 0.59 * w.g + 0.11 * w.b > 0.6 }
    readonly property color plate: mono ? t.cBg : t.bevel ? t.sBg : Qt.rgba(1, 1, 1, lightWords ? 0.14 : 0.55)
    readonly property color plateInk: mono ? t.cText : t.bevel ? t.sText : t.winText
    readonly property real gap: 12
    readonly property bool tight: width < 900
    readonly property real middle: tight ? 78 : Math.max(128, Theme.fs(13) * 8 + 24)
    readonly property real sideW: Math.floor((width - 2 * gap - middle) / 2)

    SideFolder {
        id: leftSide
        x: sides.gap; width: sides.sideW
        height: parent.height - sides.gap - strip.room
        host: sides.host; sides: sides
        onLeft: true; other: rightSide
        marks: compared.leftMarks
    }
    SideFolder {
        id: rightSide
        x: sides.width - sides.gap - width; width: sides.sideW
        height: leftSide.height
        host: sides.host; sides: sides
        other: leftSide
        marks: compared.rightMarks
        choosing: true
    }

    component SendButton: Rectangle {
        id: send
        required property SideFolder from
        property string icon: ""
        readonly property int count: from.selection.length
        readonly property bool ready: count > 0 && from.open && from.other.open && from.path !== from.other.path
        readonly property bool hot: ready && mouse.containsMouse
        width: sides.middle - 24; height: sides.tight ? 66 : Math.max(92, label.implicitHeight + hint.implicitHeight + 62)
        radius: sides.square ? 0 : 18
        color: ready ? (sides.mono ? sides.t.cText : hot ? Qt.darker(sides.t.accent, 1.1) : sides.t.accent)
             : sides.plate
        border.width: activeFocus ? 3 : ready && !sides.mono ? 0 : 1
        border.color: activeFocus ? sides.t.winText : sides.mono ? sides.t.cText : sides.t.panelBorder
        opacity: ready || sides.mono ? 1 : 0.75
        scale: mouse.pressed && ready ? 0.97 : 1
        readonly property color ink: ready ? (sides.mono ? sides.t.cBg : sides.t.onAccent) : sides.plateInk
        activeFocusOnTab: ready
        Keys.onReturnPressed: sides.send(from, false)
        Keys.onSpacePressed: sides.send(from, false)
        Accessible.role: Accessible.Button
        Accessible.name: from.other.open ? qsTr("Copy to “%1”").arg(from.other.name) : qsTr("Copy to the other side")
        Accessible.description: label.text
        PathIcon {
            anchors.horizontalCenter: parent.horizontalCenter
            y: sides.tight ? 8 : 13
            size: sides.tight ? 24 : 30; lineWidth: 2.4
            path: send.icon
            color: send.ink
        }
        Text {
            id: label
            x: 6; y: sides.tight ? 37 : 48; width: parent.width - 12
            horizontalAlignment: Text.AlignHCenter
            fontSizeMode: Text.HorizontalFit; minimumPixelSize: 9
            elide: Text.ElideRight
            text: sides.tight ? (send.count > 0 ? send.count : qsTr("Copy")) : send.count > 0 ? qsTr("Copy %1").arg(send.count) : qsTr("Copy")
            color: send.ink
            font.family: sides.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Text {
            id: hint
            visible: !sides.tight
            x: 8; anchors.top: label.bottom; anchors.topMargin: 3; width: parent.width - 16
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
            text: !send.from.other.open ? qsTr("choose a place") : qsTr("to “%1”").arg(send.from.other.name)
            textFormat: Text.PlainText
            color: send.ink; opacity: 0.85
            font.family: sides.t.font; font.pixelSize: Theme.fs(11)
        }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: { sides.now = send.from; sides.send(send.from, false); sides.takeFocus() } }
        // (Ctrl+Enter copies from the side the keyboard is in)
        HoverTip { target: send; hovered: mouse.containsMouse; text: send.Accessible.name + (sides.now === send.from ? " (Ctrl+Enter)" : "") }
    }
    Column {
        id: buttons
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.min(170, Math.max(12, Math.round((leftSide.height - height) * 0.4)))
        spacing: 12
        SendButton { from: leftSide; icon: "M4 12h15 M13 6l6 6l-6 6" }
        SendButton { from: rightSide; icon: "M20 12H5 M11 6l-6 6l6 6" }
    }
    // Back to one folder
    Item {
        id: one
        visible: buttons.y + buttons.height + height + 12 < leftSide.height
        anchors.horizontalCenter: parent.horizontalCenter
        y: leftSide.height - height
        width: sides.middle - 24; height: oneText.y + oneText.implicitHeight + 8
        activeFocusOnTab: true
        Keys.onReturnPressed: sides.host.toggleSideBySide()
        Keys.onSpacePressed: sides.host.toggleSideBySide()
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Show one folder (F3)")
        Rectangle {
            anchors.fill: parent
            radius: sides.square ? 0 : 12
            // (the classic backdrops have a pattern: words need something plain under them)
            color: sides.square ? (oneMouse.containsMouse ? sides.t.cHover : sides.plate) : oneMouse.containsMouse ? sides.plate : "transparent"
            border.width: one.activeFocus ? 2 : sides.square ? 1 : 0
            border.color: one.activeFocus && !sides.mono ? sides.t.accent : sides.mono ? sides.t.cText : sides.t.panelBorder
        }
        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; y: 8; size: 20; lineWidth: 1.8; path: "M4 5h16v14H4z"; color: sides.plateInk; opacity: 0.85 }
        Text {
            id: oneText
            x: 4; y: 32; width: parent.width - 8
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("One folder")
            color: sides.plateInk; opacity: sides.square ? 1 : 0.85
            font.family: sides.t.font; font.pixelSize: Theme.fs(11.5)
        }
        MouseArea { id: oneMouse; anchors.fill: parent; hoverEnabled: true; onClicked: sides.host.toggleSideBySide() }
        HoverTip { target: one; hovered: oneMouse.containsMouse; text: one.Accessible.name }
    }

    JobStrip {
        id: strip
        readonly property real room: wanted ? implicitHeight + sides.gap : 0
        x: sides.gap; width: sides.width - 2 * sides.gap
        height: implicitHeight
        y: parent.height - sides.gap - height
    }
    Toast {
        host: sides.host
        z: 20
        most: sides.width - 80
        anchors.horizontalCenter: parent.horizontalCenter
        y: leftSide.height - height - 60
    }
}
