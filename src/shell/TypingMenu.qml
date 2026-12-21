import QtQuick
import Zirah.Ui
import Zirah.Shell

// The typing menu, under the top bar's flag or "EN" (canvas boards TypingCJK,
// step "Switching", and KeyboardFlag, step "The typing menu"): the ways to
// type with a tick on the one in use and each one's flag or letters
// (Ctrl+Space goes to the next), then Emoji and symbols (Super+.), the
// on-screen keyboard and Typing settings… (Language & Region › Typing).
Item {
    id: menu
    readonly property var t: Theme.t
    readonly property bool square: t.popRadius === 0
    readonly property bool mono: t.style === "mono"
    width: 310
    height: col.implicitHeight + 16
    focus: true

    readonly property bool letters: Shell.topBar.keyboard === "letters"
    component Entry: Rectangle {
        id: entry
        property string glyph: ""
        property string flag: ""
        property string tag: ""
        property string label: ""
        property string hint: ""
        property bool ticked: false
        signal picked()
        width: col.width; height: 32
        radius: menu.square ? 0 : 6
        color: area.containsMouse ? (menu.mono ? menu.t.text : menu.t.hover) : "transparent"
        readonly property color ink: area.containsMouse && menu.mono ? menu.t.popSolid : menu.t.text
        Accessible.role: Accessible.MenuItem
        Accessible.name: label + (ticked ? qsTr(", in use") : "")
        Text { x: 8; anchors.verticalCenter: parent.verticalCenter; visible: entry.ticked; text: "✓"; color: entry.ink
               font.family: menu.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
        Text { x: 28; width: 22; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignHCenter
               visible: !flagPic.shown
               text: entry.glyph; color: entry.ink; font.family: menu.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
        // Its flag, as on the bar, with the tag two ways sharing one have
        FlagPicture {
            id: flagPic
            readonly property bool shown: entry.flag !== "" && ready && !menu.letters
            visible: shown
            x: 28; anchors.verticalCenter: parent.verticalCenter
            code: entry.flag
            mono: menu.mono
            height: 15; width: Math.round(height * aspect)
        }
        Text { visible: flagPic.shown && entry.tag !== ""; x: 28 + flagPic.width + 3; anchors.verticalCenter: parent.verticalCenter
               text: entry.tag; color: entry.ink; font.family: menu.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold }
        Text { x: flagPic.shown && entry.tag !== "" ? 76 : 60; width: parent.width - x - hintText.implicitWidth - 16; anchors.verticalCenter: parent.verticalCenter
               elide: Text.ElideRight; text: entry.label; color: entry.ink; font.family: menu.t.font; font.pixelSize: Theme.fs(13) }
        Text { id: hintText; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
               text: entry.hint; color: area.containsMouse && menu.mono ? entry.ink : menu.t.muted; font.family: menu.t.font; font.pixelSize: Theme.fs(11) }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: entry.picked() }
    }

    Column {
        id: col
        x: 8; y: 8
        width: parent.width - 16
        spacing: 1
        Text { leftPadding: 8; topPadding: 4; bottomPadding: 4; text: qsTr("TYPING"); color: menu.t.muted
               font.family: menu.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6 }
        Repeater {
            model: Typing.methods
            delegate: Entry {
                required property var modelData
                required property int index
                glyph: modelData.short
                flag: modelData.flag || ""
                tag: modelData.tag || ""
                label: modelData.name.split(" (")[0] + " · " + modelData.sub
                hint: index === 1 ? qsTr("Ctrl+Space") : ""
                ticked: modelData.id === Typing.current
                onPicked: { Typing.switchTo(modelData.id); Shell.closePanels() }
            }
        }
        Rectangle { width: parent.width - 8; x: 4; height: 1; color: menu.t.divider }
        Item { width: 1; height: 3 }
        Entry { glyph: "☺"; label: qsTr("Emoji and symbols"); hint: "Super+."; onPicked: { Shell.closePanels(); Shell.openEmoji() } }
        Entry { glyph: "⌨"; label: qsTr("On-screen keyboard"); ticked: Typing.keyboardShown
                onPicked: { Shell.closePanels(); Typing.keyboardShown = !Typing.keyboardShown } }
        Entry { glyph: "⚙"; label: qsTr("Typing settings…"); onPicked: Shell.openSettingsPage("language/typing") }
    }
}
