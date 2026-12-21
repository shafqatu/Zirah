import QtQuick
import Zirah.Ui

// A file's tile in the list: its kind's colour and a line drawing. Mono draws
// it white with a black outline, like the design.
Rectangle {
    id: tile
    property string kind: "other"
    property int size: 34
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property var kinds: ({
        "disk": ["#475569", "M4 6h16v12H4z M7 14.5h4 M16 14.5h1"],
        "video": ["#DB2777", "M3 7h12v10H3z M15 10.5l6-3v9l-6-3"],
        "audio": ["#7C3AED", "M4 10v4 M8 7v10 M12 4v16 M16 8v8 M20 11v2"],
        "image": ["#0284C7", "M4 5h16v14H4z M4 16l5-5 4 4 2-2 5 5 M15.5 9h.01"],
        "archive": ["#D97706", "M6 3h12v18H6z M12 3v2 M12 7v2 M12 11v2 M10.5 15h3v3h-3z"],
        "pdf": ["#DC2626", "M7 3h7l4 4v14H7z M14 3v4h4 M9.5 12.5h5 M9.5 16h5"],
        "doc": ["#2563EB", "M7 3h7l4 4v14H7z M14 3v4h4 M9.5 12.5h5 M9.5 16h5"],
        "font": ["#0891B2", "M5 19l6-14h2l6 14 M8 14h8"],
        "program": ["#334155", "M4 5h16v14H4z M7 9l3 3-3 3 M12 15h5"],
        "other": ["#64748B", "M7 3h7l4 4v14H7z M14 3v4h4"]
    })
    readonly property var look: kinds[kind] || kinds.other
    width: size; height: size
    radius: t.appRadius === 0 ? 0 : Math.round(size * 0.24)
    color: mono ? "#FFFFFF" : look[0]
    border.width: mono ? 1 : 0
    border.color: "#000000"
    PathIcon {
        anchors.centerIn: parent
        size: Math.round(tile.size * 0.53)
        path: tile.look[1]
        color: tile.mono ? "#000000" : "#FFFFFF"
        lineWidth: 2
    }
}
