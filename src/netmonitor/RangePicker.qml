import QtQuick
import Zirah.Ui

// Now / Today / This month, as a segmented control that also works from the
// keyboard: Tab to it, Left and Right to choose.
FocusScope {
    id: picker
    property string current: "now"
    property bool enabled: true
    signal picked(string value)
    // (each tip: its command's menu name and key, Ctrl+1 to 3)
    readonly property var options: [{ label: qsTr("Now"), value: "now", command: "rangeNow" }, { label: qsTr("Today"), value: "today", command: "rangeToday" },
                                    { label: qsTr("This month"), value: "month", command: "rangeMonth" }]
    implicitWidth: seg.implicitWidth
    implicitHeight: seg.implicitHeight
    activeFocusOnTab: enabled
    Accessible.role: Accessible.PageTabList
    Accessible.name: qsTr("Time")

    function step(dir) {
        const i = options.findIndex(o => o.value === current)
        const next = Math.max(0, Math.min(options.length - 1, i + dir))
        if (next !== i) picked(options[next].value)
    }
    Keys.onLeftPressed: step(-1)
    Keys.onRightPressed: step(1)

    Segmented {
        id: seg
        enabled: picker.enabled
        itemHeight: 26; fontSize: 12
        options: picker.options
        current: picker.current
        onPicked: (v) => { picker.forceActiveFocus(); picker.picked(v) }
    }
    Rectangle {   // keyboard focus
        visible: picker.activeFocus
        anchors.fill: seg; anchors.margins: -3
        radius: Theme.c.segRadius + 3
        color: "transparent"; border.width: 2; border.color: Look.link
    }
}
