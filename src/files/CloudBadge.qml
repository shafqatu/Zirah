import QtQuick
import Zirah.Ui

// Where a file in a cloud drive is, as a small round badge on its icon (the
// canvas board "Cloud drives in Files"):
//   kept       a filled check: kept on this computer (a kept folder)
//   here       an outlined check: here for now (opened lately, in the cache)
//   online     a cloud: only at the service; opening fetches it
//   uploading  an arrow up: changed here, going up
//   fetching   an arrow down: coming down (a kept folder filling)
//   needs      "!": changed in two places, or an upload that keeps failing
// and, anywhere, where it came from ("Open it just this once"):
//   web        a globe: it came from the internet
Item {
    id: badge
    property string state_: ""
    property real size: 18
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool web: state_ === "web"
    readonly property bool tiny: web && size < 15   // in a list: the badge's own edge is the globe's
    visible: state_ !== ""
    width: size; height: size

    readonly property color fill: {
        if (mono) return state_ === "kept" || state_ === "needs" || state_ === "uploading" || state_ === "fetching" ? t.cText : t.cBg
        if (state_ === "kept") return t.okDot
        if (state_ === "here") return t.dark ? "#14281C" : "#FFFFFF"
        if (state_ === "online") return t.dark ? "#1E293B" : "#FFFFFF"
        if (state_ === "uploading" || state_ === "fetching") return t.dark ? "#3B82F6" : "#2563EB"
        if (state_ === "needs") return t.dark ? "#F59E0B" : "#D97706"
        if (state_ === "web") return t.dark ? "#1E293B" : "#FFFFFF"
        return "transparent"
    }
    readonly property color ink: {
        if (mono) return state_ === "kept" || state_ === "needs" || state_ === "uploading" || state_ === "fetching" ? t.cBg : t.cText
        if (state_ === "here") return t.okDot
        if (state_ === "online") return t.dark ? "#CBD5E1" : "#475569"
        if (state_ === "web") return t.accent
        return "#FFFFFF"
    }
    readonly property string path: state_ === "kept" || state_ === "here" ? "M6.5 12.5l3.5 3.5 7.5-8"
                                  : state_ === "online" ? "M7.5 16.5a3 3 0 0 1-.4-6A4.5 4.5 0 0 1 15.8 9a3.4 3.4 0 0 1 .7 6.7z"
                                  : state_ === "uploading" ? "M12 17V7.5 M8 11l4-4 4 4"
                                  : state_ === "fetching" ? "M12 7v9.5 M8 13l4 4 4-4"
                                  : tiny ? "M3 12h18 M12 3c2.6 2.6 3.8 5.6 3.8 9s-1.2 6.4-3.8 9c-2.6-2.6-3.8-5.6-3.8-9s1.2-6.4 3.8-9z"
                                  : web ? "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z"
                                  : "M12 7v6 M12 16.5h.01"

    Rectangle {
        anchors.fill: parent
        radius: badge.t.appRadius === 0 && !badge.web ? 2 : width / 2   // (the globe stays round)
        color: badge.fill
        border.width: badge.web ? 1 : badge.mono || badge.state_ === "here" || badge.state_ === "online" ? 1.5 : (badge.t.dark ? 0 : 1.5)
        border.color: badge.mono ? badge.t.cText : badge.tiny ? badge.ink : badge.web ? (badge.t.dark ? Qt.rgba(1, 1, 1, 0.28) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.2))
                    : badge.state_ === "here" ? badge.t.okDot
                    : badge.state_ === "online" ? (badge.t.dark ? Qt.rgba(1, 1, 1, 0.35) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.25))
                    : (badge.t.dark ? "transparent" : "#FFFFFF")
    }
    PathIcon {
        anchors.centerIn: parent
        size: badge.tiny ? badge.size * 1.28 : badge.web ? Math.round(badge.size * 0.62) : badge.size * 0.78
        lineWidth: badge.tiny ? 1.5 : badge.state_ === "online" ? 1.7 : 2.4
        path: badge.path
        color: badge.ink
    }
    Accessible.role: Accessible.StaticText
    Accessible.name: state_ === "kept" ? qsTr("Kept on this computer") : state_ === "here" ? qsTr("Here for now")
                   : state_ === "online" ? qsTr("Online only") : state_ === "uploading" ? qsTr("Uploading")
                   : state_ === "fetching" ? qsTr("Coming down") : web ? qsTr("Came from the internet") : qsTr("Needs you")
}
