import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Control Panel › Travel (src/travel; canvas boards TravelMode and
// TravelHome): the trip you're on or could pack for, the six stricter locks,
// and what to know before you go. "travel/locks", "travel/pin", "travel/pinoff"
// and "travel/wrong" open their part.
Column {
    id: page
    property var host
    property string part: "trip"
    spacing: 14
    readonly property string phase: Travel.trip.phase || ""
    readonly property bool away: Travel.away
    property Component headerTools: Component {
        PushButton { height: 30; primary: true; visible: !page.away; icon: TravelLook.icons.bag; text: page.phase === "packing" ? qsTr("Go on packing…") : qsTr("Pack for a trip…"); onClicked: Travel.openWindow(page.phase === "packing" ? [] : ["--pack"]) }
    }
    Component.onCompleted: { Travel.readLocks(); DiskKey.refresh(); if (host) show(host.subPage) }
    onHostChanged: show(host.subPage)
    function show(p) {
        if (p === "locks" || p === "pin" || p === "pinoff") part = "locks"
        else if (p === "wrong") part = "wrong"
        if (p === "pin" || p === "pinoff") Qt.callLater(() => disk.show(p === "pin" ? "road" : "roadoff"))
    }
    Connections {
        target: ControlPanel
        function onPageRequested(p) { if (p.startsWith("travel/")) page.show(p.substring(7)) }
    }
    function askPin(mode) { disk.show(mode) }

    Segmented {
        fontSize: 12.5; itemHeight: 28
        options: [{ value: "trip", label: qsTr("Your trip") }, { value: "locks", label: qsTr("Stricter while away") }, { value: "wrong", label: qsTr("If something goes wrong") }]
        current: page.part
        onPicked: (v) => page.part = v
    }
    Loader {
        width: parent.width
        source: page.part === "locks" ? "TravelLocks.qml" : page.part === "wrong" ? "TravelWrong.qml" : "TravelTrip.qml"
        onLoaded: item.page = page
    }
    // The PIN is the disk's own: the same dialog as Security Center's
    DiskDialog {
        id: disk
        host: page.host
        onFinishedChanged: if (finished) Travel.pinForTrip = disk.mode === "road"
        onOpenChanged: if (!open) { DiskKey.refresh(); Travel.readLocks() }
    }
}
