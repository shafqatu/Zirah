import QtQuick
import Zirah.Ui
import Zirah.Shell

// One key of the shortcut sheet's keyboard (ShortcutSheet.qml): what's written
// on it, and lit, the word and picture of what it does now. Shift, Ctrl and
// Alt tell how many keys they would light, and a click holds them.
Rectangle {
    id: key
    property var k: ({})              // KeySheet.rows: { key, role, cap, width }
    property var lit: null            // KeySheet.lit's, or null
    property bool slim: false         // the two low rows on top: no picture
    property bool narrow: false       // a small screen: pictures only, the words are below
    property bool searching: false
    property bool found: false
    signal pressed()
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property string part: (k.role || "").replace("2", "")
    readonly property bool first: part !== "" && part === k.role
    readonly property bool held: part === "super" || (part !== "" && KeySheet.mods.indexOf(part) >= 0)
    // Shift, Ctrl and Alt can be clicked, the left ones
    readonly property bool turns: first && part !== "super"
    readonly property int more: turns ? (KeySheet.more[part] || 0) : 0
    readonly property bool on: lit !== null
    readonly property bool arrow: ["KEY_LEFT", "KEY_RIGHT", "KEY_UP", "KEY_DOWN"].indexOf(k.key) >= 0
    // The classic looks' buttons are gray as the sheet: held keys are dark there
    readonly property color heldBg: t.style === "unix" ? (t.dark ? "#8FA3D6" : "#4A5C88") : t.style === "gray" ? (t.dark ? "#F2F2F2" : "#000000") : mono ? t.text : t.style === "gel" ? t.pBg2 : t.pBg
    readonly property color heldInk: t.style === "unix" ? (t.dark ? "#111111" : "#FFFFFF") : t.style === "gray" ? (t.dark ? "#000000" : "#FFFFFF") : mono ? t.popSolid : t.pText
    readonly property color ink: held ? heldInk : on ? t.sText : turns ? t.text : t.muted

    radius: t.popRadius === 0 ? 0 : narrow ? 6 : 8
    color: held ? heldBg : on ? t.sBg : turns && mouse.containsMouse ? t.hover : "transparent"
    border.width: 1
    border.color: held ? heldBg : on ? t.sBorder : turns ? t.accent : t.divider
    opacity: searching && !found && !held ? 0.28 : 1
    // Comes up from below as it lights (ShortcutSheet.qml)
    property real low: 0
    transform: Translate { y: key.held || (mouse.pressed && key.on) ? 2 : key.low }

    Rectangle {
        // The classic looks' buttons shade downwards
        anchors.fill: parent; anchors.margins: 1
        visible: key.on && !key.held && key.t.style !== "frosted" && !key.mono
        radius: Math.max(0, parent.radius - 1)
        gradient: Gradient { GradientStop { position: 0; color: key.t.sBg } GradientStop { position: 1; color: key.t.sBg2 } }
    }
    Rectangle {
        anchors.fill: parent; radius: parent.radius
        visible: key.on && mouse.containsMouse
        color: key.t.hover
    }
    Rectangle {
        // A lit key's front edge
        visible: key.on && !key.held && !(mouse.pressed)
        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
        width: parent.width - Math.max(0, key.radius * 1.2); height: key.narrow ? 2 : 3
        color: key.mono ? key.t.text : key.t.dark ? Qt.lighter(key.t.sBorder, 1.3) : Qt.darker(key.t.sBorder, 1.25)
    }
    Rectangle {
        // Found
        visible: key.searching && key.found
        anchors.fill: parent; anchors.margins: -3
        z: 2
        radius: parent.radius === 0 ? 0 : parent.radius + 2
        color: "transparent"
        border.width: 3; border.color: key.mono ? key.t.text : key.t.accent
    }
    Text {
        id: capText
        x: key.narrow ? 5 : 7; y: key.narrow || key.slim ? 4 : 6
        width: parent.width - x - 2
        text: key.k.cap || ""
        elide: Text.ElideRight
        color: key.ink
        opacity: key.on || key.turns || key.held ? 1 : 0.75
        font.family: key.t.font
        font.pixelSize: key.arrow ? 15 : 13
        font.weight: key.on || key.turns || key.held ? Font.DemiBold : Font.Medium
    }
    SheetPic {
        visible: key.on && !key.slim
        what: key.on && !key.slim ? key.lit.pic : ""
        ink: key.ink
        fill: key.mono || key.classic ? (key.mono ? key.t.text : key.t.accent) : key.t.accent
        px: key.narrow ? 18 : 25
        anchors { right: parent.right; top: key.narrow ? undefined : parent.top; bottom: key.narrow ? parent.bottom : undefined
                  rightMargin: key.narrow ? 4 : 6; topMargin: 5; bottomMargin: 5 }
    }
    Text {
        id: word
        // A long word needs the whole key
        readonly property bool tight: text.split(" ").some(w => w.length > 8)
        visible: text !== "" && !key.narrow
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: tight || key.slim ? 5 : 7; rightMargin: 1; bottomMargin: key.slim ? 4 : 6 }
        text: key.on ? key.lit.word : key.turns ? (key.held ? (KeySheet.up === "held" ? qsTr("held") : "") : key.more > 0 ? qsTr("%1 more").arg(key.more) : "")
            : key.first && KeySheet.up === "held" ? qsTr("held") : ""
        wrapMode: key.slim ? Text.NoWrap : Text.WordWrap
        maximumLineCount: key.slim ? 1 : 3
        elide: key.slim ? Text.ElideRight : Text.ElideNone
        lineHeight: 0.9
        color: key.on || key.held ? key.ink : key.mono ? key.t.text : key.t.dark && !key.classic ? key.t.accent : key.classic ? key.t.text : key.t.accent
        font.family: key.t.font; font.pixelSize: 12; font.weight: Font.DemiBold
        font.letterSpacing: tight ? (key.mono ? -0.8 : -0.5) : key.mono ? -0.4 : key.slim ? -0.35 : -0.15
        // For the pictures: a word that doesn't fit its key is told
        Timer {
            running: KeySheet.picture && key.on; interval: 1200
            onTriggered: if (word.visible && (word.contentWidth > word.width + 0.5 || word.truncated || (!key.slim && word.contentHeight > key.height - 24 && word.lineCount > 2)))
                console.warn("zirah-sheet: doesn't fit on its key:", word.text, Math.round(word.contentWidth - word.width), "px wider,", word.lineCount, "lines")
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: key.on || key.turns
        enabled: key.on || key.turns
        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: key.pressed()
    }
    // What a lit key does, in full (its key shows a word or, on a small screen, only a picture)
    HoverTip { target: key; hovered: mouse.containsMouse && key.on; text: key.on ? key.lit.full || "" : "" }
    Accessible.role: on || turns ? Accessible.Button : Accessible.StaticText
    Accessible.ignored: !on && !turns
    Accessible.name: on ? (k.key === "KEY_SPACE" ? qsTr("Space") : k.cap) + ": " + lit.full : turns ? k.cap + (held ? ", " + qsTr("held") : more > 0 ? ", " + qsTr("%1 more").arg(more) : "") : ""
}
