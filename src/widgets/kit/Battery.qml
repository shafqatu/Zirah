import QtQuick

// The battery, from the host (needs reads: ["battery"]): present, percent
// (0–100), charging. present is false without one, or when not allowed.
QtObject {
    readonly property var _b: WidgetFeed.battery || ({})
    readonly property bool present: _b.present === true
    readonly property int percent: Math.max(0, Math.min(100, Math.round(Number(_b.percent) || 0)))
    readonly property bool charging: _b.charging === true
}
