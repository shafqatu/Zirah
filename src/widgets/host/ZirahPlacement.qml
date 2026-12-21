import QtQuick
import Zirah.Widgets
import Zirah.WidgetHost

// One of Zirah's own widgets on the desktop, drawn by the host (its file in
// zirah/, the registry zirah/ownwidgets.json): a kit WidgetWindow on the
// Bottom layer where widgets.json says, which reports being dragged or
// removed. A person's own and shared widgets never come here: each runs in
// zirah-widget-walled (children.h).
WidgetWindow {
    id: placed
    required property var entry
    screenName: entry.screen
    px: entry.x
    py: entry.y
    extraRows: (entry.menu || []).map(r => ({ name: r.name, label: qsTranslate("Widgets", r.label) }))
    onMoved: (screen, x, y) => Host.moved(entry.id, screen, x, y)
    onRemoveAsked: Host.removePlacement(entry.id)
    onExtraPicked: (name) => { if (widget.item && typeof widget.item.menuPicked === "function") widget.item.menuPicked(name) }

    Loader {
        id: widget
        source: Qt.resolvedUrl(placed.entry.file)
    }
}
