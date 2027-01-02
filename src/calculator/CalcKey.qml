import QtQuick
import Zirah.Ui

// One key of the calculator: a moulded cap with a front edge and a shadow,
// pressed down when clicked or typed on the keyboard (lit). The classic
// looks bevel theirs, Mono draws a black outline with a hard shadow, Gel
// gives it a glossy top. `sub` is a second function printed above the key
// in amber (the 2nd key). `tip`: what a symbol key does, and its key on the
// keyboard, shown after the pointer rests on it.
Item {
    id: k
    property string label: ""
    property string name: label             // what a screen reader says
    property string tip: ""                 // what it does, on hover ("" for keys that say it themselves)
    property string sub: ""
    property string kind: "digit"           // digit fn op mem clear eq
    property var pal
    property bool lit: false                // typed on the keyboard, or chosen (a screen's tab)
    property string family: "Inter"
    property real size: 19
    // (a screen's tab: its name may take two lines before it gets smaller, as
    // Arabic "الرسم البياني" was cut at the narrowest window, 25 Dec 2026)
    property bool twoLines: false
    signal clicked()
    readonly property var c: pal ? pal[kind] : null
    readonly property bool down: mouse.pressed || lit
    readonly property real depth: pal.bevel || pal.mono ? 0 : 5
    readonly property real r: pal.square ? (pal.mono ? 6 : 0) : 8
    readonly property real press: down ? depth - 1 : 0
    readonly property real subH: sub !== "" ? Math.round(size * 0.8) : 0

    Accessible.role: Accessible.Button
    Accessible.name: name
    Accessible.onPressAction: k.clicked()

    Text {
        visible: k.sub !== ""
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        text: k.sub
        color: k.pal.second
        font.family: k.family; font.pixelSize: Math.round(k.size * 0.6); font.weight: Font.DemiBold
    }
    Item {
        id: capArea
        y: k.subH
        width: parent.width; height: parent.height - k.subH
        // a soft shadow on the body
        Rectangle {
            visible: k.depth > 0
            x: 1; y: 3; width: parent.width - 2; height: parent.height
            radius: k.r + 1
            color: Qt.rgba(0, 0, 0, k.pal.dark ? 0.45 : 0.18)
        }
        Rectangle {
            visible: k.depth > 0
            x: -1; y: 1; width: parent.width + 2; height: parent.height + 1
            radius: k.r + 2
            color: Qt.rgba(0, 0, 0, 0.06)
        }
        // Mono's hard shadow
        Rectangle {
            visible: k.pal.mono && !k.down
            x: 3; y: 3; width: parent.width; height: parent.height
            radius: k.r
            color: k.c.side
        }
        // the cap's front edge
        Rectangle {
            visible: k.depth > 0
            y: k.press; width: parent.width; height: parent.height - k.press
            radius: k.r
            color: k.c.side
        }
        // the top
        Rectangle {
            id: face
            x: k.pal.mono && k.down ? 3 : 0
            y: (k.pal.mono && k.down ? 3 : 0) + k.press
            width: parent.width; height: parent.height - k.depth
            radius: k.r
            border.width: k.pal.mono ? 2 : (k.pal.bevel ? 1 : 0)
            border.color: k.pal.mono ? k.c.side : k.pal.edge
            gradient: Gradient {
                GradientStop { position: 0; color: k.down && !k.pal.bevel ? Qt.darker(k.c.top, 1.06) : k.c.top }
                GradientStop { position: 1; color: k.down && !k.pal.bevel ? Qt.darker(k.c.bot, 1.06) : k.c.bot }
            }
            // a light rim along the top edge
            Rectangle {
                visible: k.depth > 0
                x: k.r * 0.5; y: 1; width: parent.width - k.r; height: 1
                color: Qt.rgba(1, 1, 1, k.pal.dark ? 0.18 : 0.75)
            }
            // Gel: the glossy top half
            Rectangle {
                visible: k.pal.gloss
                x: 2; y: 1; width: parent.width - 4; height: parent.height * 0.48
                radius: Math.max(0, k.r - 2)
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.rgba(1, 1, 1, k.pal.night ? 0.32 : 0.75) }
                    GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0.08) }
                }
            }
            // the classic looks' bevel: light top left, dark bottom right (sunken while pressed)
            Item {
                visible: k.pal.bevel
                anchors.fill: parent; anchors.margins: 1
                readonly property color hi: k.down ? k.pal.digit.side : k.pal.rim
                readonly property color lo: k.down ? k.pal.rim : k.pal.digit.side
                Rectangle { width: parent.width; height: 2; color: parent.hi; opacity: 0.85 }
                Rectangle { width: 2; height: parent.height; color: parent.hi; opacity: 0.85 }
                Rectangle { y: parent.height - 2; width: parent.width; height: 2; color: parent.lo }
                Rectangle { x: parent.width - 2; width: 2; height: parent.height; color: parent.lo }
            }
            // pointing at it
            Rectangle {
                visible: mouse.containsMouse && !k.down
                anchors.fill: parent
                radius: k.r
                color: k.pal.mono ? "transparent" : (k.pal.dark || k.kind === "eq" || k.kind === "clear" ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.04))
                border.width: k.pal.mono ? 1 : 0
                border.color: k.c.side
            }
            Text {
                id: keyWords
                anchors.centerIn: parent
                anchors.verticalCenterOffset: k.pal.bevel && k.down ? 1 : 0
                width: parent.width - 8
                height: k.twoLines ? parent.height - 4 : implicitHeight
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                wrapMode: k.twoLines ? Text.WordWrap : Text.NoWrap
                maximumLineCount: k.twoLines ? 2 : 1
                lineHeight: k.twoLines ? 0.9 : 1
                fontSizeMode: k.twoLines ? Text.Fit : Text.HorizontalFit
                minimumPixelSize: 9
                text: k.label
                color: k.c.text
                font.family: k.family
                font.pixelSize: k.size * (k.kind === "mem" && k.label.length <= 3 ? 0.72 : (k.label.length > 2 ? 0.8 : 1))
                font.weight: k.kind === "digit" ? Font.Medium : Font.DemiBold
            }
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: k.clicked() }
    // (a name cut short, Hungarian's "Mértékegységek" on a narrow window's tab, shows whole in the tip)
    HoverTip { target: k; hovered: mouse.containsMouse && (k.tip !== "" || keyWords.truncated); text: k.tip !== "" ? k.tip : k.label }
}
