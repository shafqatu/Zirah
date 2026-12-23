import QtQuick
import Zirah.Ui
import Zirah.Shell

// The menu titles of the app in front, in a row on the top bar after its name
// (the bar's "menus" item, off unless chosen). A title opens the app menu's
// card as that menu's drop-down under it (AppMenu.qml); Left and Right there
// go to the neighbouring titles. Titles that don't fit, and every title at the
// bar's tightest level, fold into », which opens the whole card at the first
// of them. Only Zirah's apps that give their list (AppCommands) have titles;
// for any other window the row is empty.
//
// The bar reads only implicitWidth and implicitHeight, and sets `sz` (its
// size table, barmodel.js) and `level` (0 roomy … 3 tightest).
Item {
    id: row
    property var sz: ({ h: 34, icon: 18, big: 20, font: 13, cap: 26, small: 10 })
    property int level: 0
    readonly property var t: Theme.t
    // Turned round as the bar is (src/language/turner.h): positions stay as written
    readonly property bool rtl: Say.rightToLeft

    // What it shows: the app's menus (Help last), then the shell's Window
    // (asked again, an app keeps its titles until it answers)
    readonly property bool has: (AppCommands.state === "ready" || AppCommands.state === "asking") && AppCommands.menus.length > 0
                                && !(Shell.focused.app || "").startsWith("org.zirah.Site.")
    readonly property var titles: {
        if (!has) return []
        const m = AppCommands.menus.filter(x => x.id !== "help").map(x => ({ id: x.id, title: x.title }))
        m.push({ id: "window", title: qsTr("Window") })
        const help = AppCommands.menus.find(x => x.id === "help")
        if (help) m.push({ id: "help", title: help.title })
        return m
    }
    // At most so many before » (by level); all in » at 3
    function roomAt(l) { return l >= 3 ? 0 : l === 2 ? 3 : l === 1 ? 6 : 9 }
    function padAt(l) { return l >= 1 ? 6 : 9 }
    readonly property int room: roomAt(level)
    readonly property var shownTitles: titles.length <= room ? titles : titles.slice(0, room)
    readonly property bool folds: titles.length > shownTitles.length
    readonly property real pad: padAt(level)

    implicitHeight: sz.cap
    implicitWidth: has ? line.implicitWidth : 0
    visible: has

    // The widths the bar plans with (BarSlot.plan, TopBar.qml): the titles as
    // each level shows them, whatever the level now. Planned with what shows
    // now, a tighter level made the titles narrower, which made room for a
    // roomier one, which made them wider again… without end: the desktop stopped
    // answering and filled the memory (0.9.6, a full bar with an app in front).
    FontMetrics { id: metrics; font.family: row.t.font; font.pixelSize: row.sz.font }
    function widthAt(l) {
        if (!has) return 0
        let w = 0
        for (const x of titles.slice(0, roomAt(l))) w += Math.ceil(metrics.advanceWidth(x.title)) + padAt(l) * 2
        return titles.length > roomAt(l) ? w + sz.font + padAt(l) * 2 : w
    }
    readonly property var plan: { const f = metrics.font; return [widthAt(0), widthAt(1), widthAt(2), widthAt(3)] }

    readonly property bool open: Shell.openPanel === "appmenu" && (AppCommands.dropMenu !== "" || AppCommands.dropWhole)
    // The card's start under a title, as written in the bar (not the screen's mirrored
    // picture): Layer.setMargins turns it round with the bar on a right-to-left desktop
    function startOf(item) { return item.mapToItem(row.Window.contentItem, 0, 0).x }
    function openAt(id, item, whole) {
        if (open && AppCommands.dropMenu === id && AppCommands.dropWhole === whole) { Shell.closePanels(); return }
        AppCommands.dropAt(id, startOf(item), whole)
        if (Shell.openPanel !== "appmenu") Shell.togglePanel("appmenu")
    }
    // Left and Right in a drop-down: the title beside it, as it's seen
    Connections {
        target: AppCommands
        function onDropStepAsked(step) {
            if (!row.open || AppCommands.dropWhole) return
            const i = row.shownTitles.findIndex(x => x.id === AppCommands.dropMenu)
            if (i < 0) return
            const n = row.shownTitles.length
            const j = (i + (row.rtl ? -step : step) + n) % n
            const item = titleItems.itemAt(j)
            if (item) AppCommands.dropAt(row.shownTitles[j].id, row.startOf(item), false)
        }
    }

    Row {
        id: line
        anchors.verticalCenter: parent.verticalCenter
        spacing: 0
        Repeater {
            id: titleItems
            model: row.shownTitles
            delegate: Rectangle {
                id: title
                required property var modelData
                readonly property bool lit: row.open && !AppCommands.dropWhole && AppCommands.dropMenu === modelData.id
                width: words.implicitWidth + row.pad * 2
                height: row.sz.cap
                radius: row.t.appRadius > 0 ? Math.min(6, height / 2) : 0
                color: lit ? (row.t.appRadius === 0 || row.t.style === "gel" ? row.t.cSelBg : row.t.hover) : (mouse.containsMouse ? row.t.hover : "transparent")
                Accessible.role: Accessible.MenuItem
                Accessible.name: modelData.title
                Text {
                    id: words
                    anchors.centerIn: parent
                    text: title.modelData.title
                    textFormat: Text.PlainText
                    color: title.lit && (row.t.appRadius === 0 || row.t.style === "gel") ? row.t.cSelText : row.t.barText
                    font.family: row.t.font; font.pixelSize: row.sz.font
                }
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: row.openAt(title.modelData.id, title, false)
                }
            }
        }
        // » : what didn't fit, in the whole card
        Rectangle {
            id: more
            visible: row.folds
            readonly property bool lit: row.open && AppCommands.dropWhole
            width: row.sz.font + row.pad * 2
            height: row.sz.cap
            radius: row.t.appRadius > 0 ? Math.min(6, height / 2) : 0
            color: lit || moreMouse.containsMouse ? row.t.hover : "transparent"
            Accessible.role: Accessible.ButtonMenu
            Accessible.name: qsTr("More menus")
            // », drawn (it turns round with the bar)
            PathIcon {
                anchors.centerIn: parent
                size: row.sz.font; lineWidth: 2.2
                path: "M6 7l5 5-5 5 M13 7l5 5-5 5"
                color: row.t.barText
            }
            MouseArea {
                id: moreMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: {
                    const first = row.titles[row.shownTitles.length]
                    if (first) row.openAt(first.id, more, true)
                }
            }
        }
    }
}
