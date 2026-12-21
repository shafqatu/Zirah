import QtQuick
import Zirah.Ui

// A card with one switch: an icon in its colour, what it does, and the
// switch at the top (VPN's kill switch and names, what waits on a metered
// network). `note` is a line under it with a dot: what it means right now.
Card {
    id: sc
    property string title
    property string sub
    property string icon: ""
    property color hue: "#64748B"
    property bool checked: false
    property bool enabled: true
    property string note: ""
    property string noteTone: ""         // ok, warn, or plain
    property string fx: ""               // one of Zirah's illustrated icons, before the line icon
    signal toggled(bool on)
    readonly property var t: Theme.t
    padding: 14
    Item {
        width: parent.width
        height: Math.max(36, words.implicitHeight)
        Item {
            id: pic
            width: 34; height: 34
            FxIcon { id: fxPic; anchors.fill: parent; size: 34; iconId: sc.fx; visible: sc.fx !== "" && available }
            NetIconBox { visible: !fxPic.visible; width: 32; path: sc.icon; hue: sc.hue }
        }
        Column {
            id: words
            x: 46
            width: parent.width - 46 - sw.width - 10
            spacing: 3
            Text { width: parent.width; wrapMode: Text.Wrap; text: sc.title; color: sc.c.text
                   font.family: sc.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text { visible: sc.sub !== ""; width: parent.width; wrapMode: Text.Wrap; text: sc.sub; color: sc.c.muted
                   font.family: sc.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.1 }
            Row {
                visible: sc.note !== ""
                topPadding: 3
                spacing: 6
                width: parent.width
                Rectangle {
                    anchors.verticalCenter: noteText.verticalCenter
                    width: 7; height: 7; radius: sc.c.square ? 0 : 3.5
                    color: sc.c.mono ? sc.c.text : sc.noteTone === "warn" ? sc.c.warn : sc.noteTone === "ok" ? sc.c.ok : sc.c.muted
                }
                Text {
                    id: noteText
                    width: parent.width - 13; wrapMode: Text.Wrap
                    text: sc.note
                    color: sc.c.mono ? sc.c.text : sc.noteTone === "warn" ? sc.c.warn : sc.noteTone === "ok" ? sc.c.ok : sc.c.muted
                    font.family: sc.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
            }
        }
        Toggle { id: sw; anchors.right: parent.right; y: 2; name: sc.title; checked: sc.checked; enabled: sc.enabled; onToggled: (on) => sc.toggled(on) }
    }
}
