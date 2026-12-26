import QtQuick
import Zirah.Ui
import Zirah.Pictures
import "PicIcons.js" as Icons

// The picture on its stage (board PicturesView, step Picture): fitted to the
// window, the floating tool bar at the top, the arrows at the sides, how big
// it's shown and its own size at the bottom. All of that fades while you look
// and comes back when the pointer moves. Moving pictures get the frames bar.
Item {
    id: stage
    property alias view: pv
    property alias moreButton: moreButton
    property bool infoOn: false
    property bool compareOn: false
    property bool gridOn: false
    property bool menuOpen: false
    property bool showChrome: true
    property bool demo: false
    signal action(string id)
    signal moreClicked(Item anchor)
    readonly property bool chrome: demo || showChrome || bar.hovered || menuOpen || pv.loading

    function poke() { showChrome = true; idle.restart() }
    Timer { id: idle; interval: 2500; onTriggered: stage.showChrome = false }
    HoverHandler { id: hover; onPointChanged: stage.poke() }

    // Where the picture is, in this item (the view sits below the tool bar)
    readonly property rect picRect: Qt.rect(pv.x + pv.pictureRect.x, pv.y + pv.pictureRect.y, pv.pictureRect.width, pv.pictureRect.height)
    // See-through parts show checks
    Image {
        readonly property rect r: stage.picRect
        visible: pv.hasAlpha && !pv.loading && pv.error === ""
        x: Math.max(pv.x, r.x); y: Math.max(pv.y, r.y)
        width: Math.min(pv.x + pv.width, r.x + r.width) - x; height: Math.min(pv.y + pv.height, r.y + r.height) - y
        fillMode: Image.Tile
        source: Tokens.mono ? "image://checker/8/FFFFFF/DDDDDD" : (Tokens.glass || Tokens.dark) ? "image://checker/8/3A3A40/2A2A2F" : "image://checker/8/FFFFFF/D8DDE4"
    }
    // A soft shadow under the picture
    Rectangle {
        readonly property rect r: stage.picRect
        visible: pv.fitted && !pv.loading && pv.error === "" && !pv.hasAlpha && r.width > 0
        x: r.x + (Tokens.mono ? 3 : 0); y: r.y + (Tokens.mono ? 3 : 6)
        width: r.width; height: r.height
        color: Tokens.mono ? Tokens.ink : Qt.rgba(0, 0, 0, Tokens.glass || Tokens.dark ? 0.5 : 0.16)
        opacity: Tokens.mono ? 1 : 0.6
    }
    PictureView {
        id: pv
        anchors.fill: parent
        // Room for the tool bar above and the labels below while fitted
        anchors.topMargin: 52; anchors.bottomMargin: pv.animated ? 104 : 30
        margin: 16
        source: PicturesApp.path
        onClicked: stage.poke()
    }
    Rectangle {
        readonly property rect r: stage.picRect
        visible: Tokens.mono && pv.fitted && r.width > 0
        x: r.x - 1; y: r.y - 1; width: r.width + 2; height: r.height + 2
        color: "transparent"; border.width: 1; border.color: Tokens.ink
    }

    // Reading a big picture, or a raw one being developed
    Rectangle {
        visible: pv.loading
        anchors.centerIn: parent
        width: loadText.implicitWidth + 28; height: 30
        radius: Tokens.square ? 0 : 15
        color: Tokens.hud
        border.width: Tokens.mono || Tokens.classic ? 1 : 0; border.color: Tokens.ink
        Text { id: loadText; anchors.centerIn: parent; text: pv.imageSize.width > 0 ? qsTr("Reading the full picture…") : qsTr("Reading…"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.hudInk }
    }
    // A picture that can't be read
    Column {
        visible: pv.error !== "" && !pv.loading
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 60)
        spacing: 10
        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 44; lineWidth: 1.4; path: Icons.ic.image; color: Tokens.stageMuted }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: PicturesApp.name; font.family: Tokens.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold; color: Tokens.stageInk; elide: Text.ElideMiddle }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; text: pv.error; font.family: Tokens.font; font.pixelSize: Theme.fs(13); color: Tokens.stageMuted }
    }

    // ---- next and previous, at the sides ----
    component RoundButton: Rectangle {
        id: rb
        property string path: ""
        property string label: ""
        property string command: ""
        signal clicked()
        width: 38; height: 38
        radius: Tokens.round ? 19 : 0
        color: Tokens.mono ? Tokens.paper : Tokens.classic ? (Tokens.unix ? "#C3C7D2" : "#EEEEEE") : Qt.rgba(15 / 255, 15 / 255, 18 / 255, rbMouse.containsMouse ? 0.6 : 0.42)
        border.width: 1; border.color: Tokens.mono || Tokens.classic ? Tokens.ink : Qt.rgba(1, 1, 1, 0.28)
        opacity: stage.chrome ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.dur } }
        Accessible.role: Accessible.Button
        Accessible.name: label
        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2.4; path: rb.path; color: Tokens.mono || Tokens.classic ? Tokens.ink : "#FFFFFF" }
        MouseArea { id: rbMouse; anchors.fill: parent; hoverEnabled: true; onClicked: rb.clicked() }
        HoverTip { target: rb; hovered: rbMouse.containsMouse; command: rb.command; text: rb.label }
    }
    RoundButton {
        visible: PicturesApp.folder.count > 1 && opacity > 0
        x: 14; anchors.verticalCenter: parent.verticalCenter
        path: Icons.ic.prev; label: qsTr("Previous picture")
        command: "previous"
        onClicked: stage.action(command)
    }
    RoundButton {
        visible: PicturesApp.folder.count > 1 && opacity > 0
        anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
        path: Icons.ic.next; label: qsTr("Next picture")
        command: "next"
        onClicked: stage.action(command)
    }

    // ---- how big, and its own size ----
    component Hud: Rectangle {
        property alias text: hudText.text
        height: 24; width: hudText.implicitWidth + 20
        radius: Tokens.square ? 0 : 12
        color: Tokens.hud
        border.width: Tokens.mono || Tokens.classic ? 1 : 0; border.color: Tokens.ink
        opacity: stage.chrome ? 1 : 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.dur } }
        Text { id: hudText; anchors.centerIn: parent; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium; color: Tokens.hudInk }
    }
    Hud {
        visible: pv.imageSize.width > 0 && !frames.visible
        x: 14; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        text: (pv.fitted ? qsTr("Fit · ") : "") + Math.round(pv.zoom * 100) + "%" + (pv.previewOnly ? qsTr(" · preview") : "")
    }
    Hud {
        visible: pv.imageSize.width > 0 && !frames.visible
        anchors.right: parent.right; anchors.rightMargin: 14; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        text: pv.imageSize.width + " × " + pv.imageSize.height + " · " + pv.kind
              + (pv.pages > 1 ? qsTr(" · page %1 of %2").arg(pv.page + 1).arg(pv.pages) : "")
              + " · " + Qt.locale().formattedDataSize(pv.bytes, 1, Locale.DataSizeTraditionalFormat)
    }
    // Pages of a TIFF (or the sizes in an icon)
    Row {
        visible: pv.pages > 1 && stage.chrome
        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        spacing: 6
        PillButton { path: Icons.ic.prev; label: qsTr("Page before"); command: "previousPage"; enabled: pv.page > 0; onClicked: stage.action(command) }
        Hud { text: qsTr("Page %1 of %2").arg(pv.page + 1).arg(pv.pages) }
        PillButton { path: Icons.ic.next; label: qsTr("Page after"); command: "nextPage"; enabled: pv.page < pv.pages - 1; onClicked: stage.action(command) }
    }

    // ---- the floating tool bar ----
    // In a narrow window whole groups make room, the last ones first; More lists
    // what they hold at the top of its menu
    readonly property real barRoom: width - 28
    property int folds: 0                     // how many groups are folded into More
    readonly property var groups: [navGroup, zoomGroup, doGroup]
    readonly property var foldedCommands: {
        const out = []
        for (let g = 0; g < folds; ++g) {
            const row = groups[groups.length - 1 - g]
            for (const k of row.children) if (k.command) out.push(k.command)
        }
        return out
    }
    function rowWidth(row) {
        let w = 0, n = 0
        for (const k of row.children) { w += k.implicitWidth; ++n }
        return w + Math.max(0, n - 1) * row.spacing
    }
    function refold() {
        // (each group's row ends with its line; the bar's row puts 2 between them)
        let total = rowWidth(lastGroup) + 10
        for (const g of groups) total += rowWidth(g) + 2
        let n = 0
        while (n < groups.length && total > barRoom) {
            total -= rowWidth(groups[groups.length - 1 - n]) + 2
            ++n
        }
        folds = n
    }
    onBarRoomChanged: Qt.callLater(refold)
    onVisibleChanged: if (visible) Qt.callLater(refold)
    Component.onCompleted: Qt.callLater(refold)
    PillBar {
        id: bar
        property bool hovered: barHover.hovered
        anchors.horizontalCenter: parent.horizontalCenter
        y: 12
        opacity: stage.chrome ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.dur } }
        HoverHandler { id: barHover }
        Row {
            id: navGroup
            visible: stage.folds < 3
            spacing: 2
            PillButton { path: Icons.ic.prev; label: qsTr("Previous (←)"); command: "previous"; enabled: PicturesApp.folder.count > 1; onClicked: stage.action(command) }
            PillButton { path: Icons.ic.next; label: qsTr("Next (→)"); command: "next"; enabled: PicturesApp.folder.count > 1; onClicked: stage.action(command) }
            PillSep {}
        }
        Row {
            id: zoomGroup
            visible: stage.folds < 2
            spacing: 2
            PillButton { path: Icons.ic.zoomOut; label: qsTr("Zoom out (−)"); command: "zoomOut"; onClicked: stage.action(command) }
            PillButton { text: qsTr("Fit"); label: qsTr("Fit to the window (F)"); command: "fit"; on: pv.fitted; onClicked: stage.action(command) }
            PillButton { path: Icons.ic.zoomIn; label: qsTr("Zoom in (+)"); command: "zoomIn"; onClicked: stage.action(command) }
            PillButton { text: "1:1"; label: qsTr("Real size (1)"); command: "actualSize"; on: !pv.fitted && Math.abs(pv.zoom - 1) < 0.001; onClicked: stage.action(command) }
            PillSep {}
        }
        Row {
            id: doGroup
            visible: stage.folds < 1
            spacing: 2
            PillButton { property bool upright: true; path: Icons.ic.rotL; label: PicturesApp.canTurn ? qsTr("Turn left ([), lossless for JPEG") : qsTr("Turn left (Edit saves a turned copy)"); command: "turnLeft"; onClicked: stage.action(command) }
            PillButton { path: Icons.ic.compare; label: qsTr("Compare (C)"); command: "compare"; on: stage.compareOn; onClicked: stage.action(command) }
            PillButton { path: Icons.ic.play; label: qsTr("Slideshow (F5)"); command: "slideshow"; onClicked: stage.action(command) }
            PillButton { path: Icons.ic.grid; label: qsTr("All in the folder (G)"); command: "grid"; on: stage.gridOn; onClicked: stage.action(command) }
            PillButton { path: Icons.ic.find; label: qsTr("Find by what’s in it (Ctrl+F)"); command: "find"; onClicked: stage.action(command) }
            PillSep {}
        }
        Row {
            id: lastGroup
            spacing: 2
            PillButton { path: Icons.ic.info; label: qsTr("Info (I)"); command: "info"; on: stage.infoOn; onClicked: stage.action(command) }
            PillButton { primary: true; path: Icons.ic.sliders; text: qsTr("Edit"); label: qsTr("Edit (E)"); command: "edit"; enabled: PicturesApp.canEdit; onClicked: stage.action(command) }
            PillButton { id: moreButton; path: Icons.ic.more; label: qsTr("More"); on: stage.menuOpen; onClicked: stage.moreClicked(moreButton) }
        }
    }

    // ---- moving pictures: frame by frame ----
    FramesBar {
        id: frames
        visible: pv.animated && stage.chrome
        view: pv
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: 14
        onAction: (id) => stage.action(id)
    }
}
