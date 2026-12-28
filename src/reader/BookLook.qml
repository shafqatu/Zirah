import QtQuick
import Zirah.Ui
import Zirah.Reader
import "Icons.js" as Icons

// Look (the board's "Look" step): the paper (Paper, Sepia, Grey, Night, or
// the desktop's own), the type, its size, the lines, the margins and the
// layout, shown as a picture and changed on the page at once. Zirah's own
// fonts unless "Use the book's own fonts and colours" is on. For every book.
Glass {
    id: pop
    required property var reader
    kind: "menu"
    visible: false
    width: 330
    height: col.height + 24
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var look: BookLibrary.look
    function open() { visible = true }
    function close() { visible = false }
    function set(key, value) { BookLibrary.setLook(key, value) }

    component Caption: Text {
        color: pop.t.muted; font.family: pop.t.font; font.pixelSize: Theme.fs(10.5)
    }
    component Choice: Rectangle {
        id: choice
        property bool on: false
        property string icon: ""
        property string tip: ""
        signal picked()
        width: 28; height: 26
        radius: pop.c.itemRadius
        color: on ? (pop.c.mono ? pop.t.text : Qt.rgba(pop.c.accent.r, pop.c.accent.g, pop.c.accent.b, 0.16)) : (cm.containsMouse ? pop.t.hover : "transparent")
        border.width: on ? 1.5 : 1
        border.color: on ? pop.c.accent : pop.c.divider
        PathIcon { lineWidth: Icons.stroke(size); anchors.centerIn: parent; size: 15; path: parent.icon; color: parent.on && pop.c.mono ? pop.t.popSolid : pop.t.text }
        MouseArea { id: cm; anchors.fill: parent; hoverEnabled: true; onClicked: parent.picked() }
        HoverTip { target: choice; hovered: cm.containsMouse; text: choice.tip }
        Accessible.role: Accessible.RadioButton
        Accessible.name: tip
        Accessible.checked: on
    }
    component LineRow: Item {
        property string label: ""
        property bool checked: false
        signal toggled(bool on)
        width: col.width; height: 28
        Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 52; text: parent.label; wrapMode: Text.Wrap
               color: pop.t.text; font.family: pop.t.font; font.pixelSize: Theme.fs(11.5) }
        Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; checked: parent.checked; name: parent.label; onToggled: (on) => parent.toggled(on) }
    }

    Column {
        id: col
        x: 12; y: 12
        width: parent.width - 24
        spacing: 10
        Item {
            width: parent.width; height: 18
            Text { text: qsTr("Look"); color: pop.t.text; font.family: pop.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Caption { anchors.right: parent.right; text: qsTr("for every book") }
        }
        // The paper
        Row {
            spacing: 8
            Repeater {
                model: [{ id: "paper", label: qsTr("Paper") }, { id: "sepia", label: qsTr("Sepia") }, { id: "grey", label: qsTr("Grey") },
                        { id: "night", label: qsTr("Night") }, { id: "theme", label: Theme.name }]
                delegate: Column {
                    required property var modelData
                    readonly property bool on: String(pop.look.paper) === modelData.id
                    readonly property var p: modelData.id === "theme" ? null : pop.reader.papers[modelData.id]
                    spacing: 4
                    Rectangle {
                        width: 52; height: 40
                        radius: pop.c.square ? 0 : 8
                        color: parent.p ? (pop.c.mono ? (parent.modelData.id === "night" ? "#000000" : "#FFFFFF") : parent.p.bg) : pop.t.cBg
                        border.width: parent.on ? 2.5 : 1
                        border.color: parent.on ? pop.c.accent : pop.c.divider
                        Text {
                            anchors.centerIn: parent
                            text: "Aa"
                            color: parent.parent.p ? (pop.c.mono ? (parent.parent.modelData.id === "night" ? "#FFFFFF" : "#000000") : parent.parent.p.ink) : pop.t.cText
                            font.family: "P052"; font.pixelSize: 17
                        }
                        MouseArea { anchors.fill: parent; onClicked: pop.set("paper", parent.parent.modelData.id) }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: parent.modelData.label
                        Accessible.checked: parent.on
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: parent.modelData.label
                        color: parent.on ? pop.c.accent : pop.t.muted
                        font.family: pop.t.font; font.pixelSize: Theme.fs(10); font.weight: parent.on ? Font.DemiBold : Font.Normal
                    }
                }
            }
        }
        // The type, each shown in itself
        Column {
            width: parent.width
            enabled: pop.look.bookFonts !== true && pop.look.bookFonts !== "true"
            opacity: enabled ? 1 : 0.45
            Repeater {
                model: [{ id: "book", face: "", note: qsTr("from the book") }, { id: "C059", face: "C059", note: "C059" }, { id: "P052", face: "P052", note: "P052" },
                        { id: "Liberation Serif", face: "Liberation Serif", note: "Liberation Serif" }, { id: "Inter", face: "Inter", note: "Inter" }]
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool on: String(pop.look.font) === modelData.id
                    width: parent.width; height: 26
                    radius: pop.c.itemRadius
                    color: on ? pop.t.cSelBg : (fm.containsMouse ? pop.t.hover : "transparent")
                    PathIcon { lineWidth: Icons.stroke(size); visible: parent.on; x: 6; anchors.verticalCenter: parent.verticalCenter; size: 12; path: Icons.check; color: pop.t.cSelText }
                    Text {
                        x: 24; anchors.verticalCenter: parent.verticalCenter
                        text: parent.modelData.id === "book" ? qsTr("As the book was made") : qsTr("The ferry left at ten")
                        color: parent.on ? pop.t.cSelText : pop.t.text
                        font.family: parent.modelData.face === "" ? pop.t.font : parent.modelData.face; font.pixelSize: 13
                    }
                    Text {
                        anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                        text: parent.modelData.note
                        color: parent.on ? pop.t.cSelText : pop.t.muted; font.family: pop.t.font; font.pixelSize: Theme.fs(9.5)
                    }
                    MouseArea { id: fm; anchors.fill: parent; hoverEnabled: true; onClicked: pop.set("font", parent.modelData.id) }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.note
                    Accessible.checked: on
                }
            }
        }
        // The size
        Row {
            width: parent.width
            spacing: 8
            Text { anchors.verticalCenter: parent.verticalCenter; text: "A"; color: pop.t.text; font.family: "P052"; font.pixelSize: 12 }
            ValueSlider {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 76
                from: 12; to: 32; step: 1
                value: Number(pop.look.size) || 18
                name: qsTr("Type size")
                onMoved: (v) => pop.set("size", Math.round(v))
            }
            Text { anchors.verticalCenter: parent.verticalCenter; text: "A"; color: pop.t.text; font.family: "P052"; font.pixelSize: 20 }
            Caption { anchors.verticalCenter: parent.verticalCenter; text: Math.round(Number(pop.look.size) || 18) + " px" }
        }
        // Lines, margins, layout
        Row {
            spacing: 10
            Column {
                spacing: 4
                Caption { text: qsTr("Lines") }
                Row {
                    spacing: 3
                    Choice { icon: "M4 7h16 M4 12h16 M4 17h16"; tip: qsTr("Close"); on: Number(pop.look.lines) <= 1.35; onPicked: pop.set("lines", 1.3) }
                    Choice { icon: "M4 6h16 M4 12h16 M4 18h16"; tip: qsTr("Comfortable"); on: Number(pop.look.lines) > 1.35 && Number(pop.look.lines) < 1.65; onPicked: pop.set("lines", 1.5) }
                    Choice { icon: "M4 5h16 M4 12h16 M4 19h16"; tip: qsTr("Airy"); on: Number(pop.look.lines) >= 1.65; onPicked: pop.set("lines", 1.75) }
                }
            }
            Column {
                spacing: 4
                Caption { text: qsTr("Margins") }
                Row {
                    spacing: 3
                    Choice { icon: "M5 4h14v16H5z M7 8h10 M7 12h10 M7 16h10"; tip: qsTr("Narrow"); on: pop.look.margins === "small"; onPicked: pop.set("margins", "small") }
                    Choice { icon: "M5 4h14v16H5z M8 8h8 M8 12h8 M8 16h8"; tip: qsTr("Medium"); on: pop.look.margins === "medium"; onPicked: pop.set("margins", "medium") }
                    Choice { icon: "M5 4h14v16H5z M10 8h4 M10 12h4 M10 16h4"; tip: qsTr("Wide"); on: pop.look.margins === "large"; onPicked: pop.set("margins", "large") }
                }
            }
            Column {
                spacing: 4
                Caption { text: qsTr("Layout") }
                Row {
                    spacing: 3
                    Choice { icon: Icons.spread; tip: qsTr("Two pages when there’s room"); on: pop.look.layout === "auto"; onPicked: pop.set("layout", "auto") }
                    Choice { icon: Icons.single; tip: qsTr("One page"); on: pop.look.layout === "one"; onPicked: pop.set("layout", "one") }
                    Choice { icon: Icons.scroll; tip: qsTr("Scrolling"); on: pop.look.layout === "scroll"; onPicked: pop.set("layout", "scroll") }
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: pop.c.divider }
        LineRow { label: qsTr("Two pages side by side when there’s room"); checked: pop.look.layout === "auto"; onToggled: (on) => pop.set("layout", on ? "auto" : "one") }
        LineRow { label: qsTr("Justify the lines"); checked: pop.look.justify === true || pop.look.justify === "true"; onToggled: (on) => pop.set("justify", on) }
        LineRow { label: qsTr("Use the book’s own fonts and colours"); checked: pop.look.bookFonts === true || pop.look.bookFonts === "true"; onToggled: (on) => pop.set("bookFonts", on) }
    }
}
