import QtQuick
import Zirah.Ui

// The words of a file on paper: a document's, a presentation's or a text's.
// What's different is marked on the old page and underlined on the new one.
Rectangle {
    id: paper
    property var model
    property bool old: false            // the older one
    property bool code: false
    property int firstChange: -1
    property string name: ""
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property color ink: "#1B1F27"
    color: t.dark && !mono ? "#EFEDE6" : "#FFFFFF"
    radius: t.appRadius === 0 ? 0 : 4
    border.width: 1
    border.color: mono ? "#000000" : t.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.16)
    clip: true
    Accessible.role: Accessible.Document
    Accessible.name: name

    readonly property string look: "<style>.x{" + (old ? (mono ? "background-color:#000000;color:#FFFFFF;" : "background-color:#FFDF7E;")
                                                       : (mono ? "text-decoration:underline;" : "background-color:#D5EBDA;text-decoration:underline;")) + "}</style>"
    // At the first change, a little below the top
    function toChange() {
        if (firstChange > 2) list.positionViewAtIndex(Math.max(0, firstChange - 1), ListView.Beginning)
        else list.positionViewAtBeginning()
    }
    Connections { target: paper.model; function onModelReset() { Qt.callLater(paper.toChange) } }

    ListView {
        id: list
        anchors.fill: parent; anchors.margins: 1
        topMargin: 14; bottomMargin: 18
        model: paper.model
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        delegate: Item {
            id: block
            required property string kind
            required property int level
            required property string html
            readonly property bool line: kind === "line"
            readonly property bool head: kind === "head" || kind === "title"
            readonly property real inset: kind === "item" ? 16 * Math.min(4, Math.max(1, level)) : 0
            width: list.width
            height: kind === "picture" ? 46 : words.implicitHeight + (line ? 0 : 8)
            Text {
                visible: block.kind === "item"
                x: 18 + block.inset - 13; text: "•"
                color: paper.ink; font.family: paper.t.font; font.pixelSize: Theme.fs(14)
            }
            Text {
                id: words
                visible: block.kind !== "picture"
                x: 18 + block.inset; width: parent.width - x - 18
                textFormat: Text.RichText
                wrapMode: Text.Wrap
                text: block.html === "" ? (block.line ? "&nbsp;" : "") : paper.look + block.html
                color: paper.ink
                font.family: paper.code && block.line ? paper.t.monoFont || "monospace" : paper.t.font
                font.pixelSize: Theme.fs(block.kind === "title" ? 21 : block.kind === "head" ? Math.max(15, 20 - 2 * block.level) : paper.code ? 12.5 : 14)
                font.weight: block.head ? Font.Bold : Font.Normal
                lineHeight: block.line && paper.code ? 1.15 : 1.25
            }
            Rectangle {
                visible: block.kind === "picture"
                x: 18; width: 64; height: 38; radius: 2
                color: "transparent"; border.width: 1; border.color: "#9AA5B4"
                PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 1.6; color: "#6B7686"; path: "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15.5 9.5v.01" }
            }
        }
    }
    Text {
        visible: list.count === 0
        anchors.centerIn: parent
        text: qsTr("Nothing in it")
        color: "#5B6472"; font.family: paper.t.font; font.pixelSize: Theme.fs(14)
    }
    ScrollBar { flickable: list; anchors.right: parent.right; y: 2; height: parent.height - 4 }
}
