import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Keyboard & Mouse › Trackpad gestures, on any touchpad (a Magic Trackpad
// named as one): each gesture drawn as fingertips moving on a pad, with what
// it does picked under it, like the hot corners (shell prefs gesture.up,
// .down, .pinch, .spread; left and right always change the desktop), then
// gestures on or off and dragging with three fingers (Wayfire's
// zirah-input; the swipes then take four fingers).
Card {
    id: card
    property var host
    padding: 16
    spacing: 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: Paint.hue("#64748B", t, c)
    readonly property var prefs: Appearance.prefs
    readonly property bool on: Input.gestures
    readonly property int fingers: Input.threeFingerDrag ? 4 : 3
    readonly property string fingerWords: fingers === 4 ? qsTr("four fingers") : qsTr("three fingers")
    function pref(key, fallback) { const v = prefs[key]; return v === undefined ? fallback : v }
    function set(key, value) { const why = ControlPanel.setPref(key, value); if (why && host) host.toast(why) }

    // The same choices as the hot corners (Desktop & Dock)
    readonly property var choices: [
        { value: "none", label: qsTr("Nothing") }, { value: "windows", label: qsTr("All windows") },
        { value: "desktops", label: qsTr("All desktops") }, { value: "desktop", label: qsTr("Show the desktop") },
        { value: "apps", label: qsTr("Apps") }, { value: "lock", label: qsTr("Lock the screen") }]
    readonly property var gestures: [
        { kind: "up", key: "gesture.up", def: "desktops", name: qsTr("Swipe up"), sub: fingerWords },
        { kind: "down", key: "gesture.down", def: "windows", name: qsTr("Swipe down"), sub: fingerWords },
        { kind: "sideways", key: "", def: "", name: qsTr("Swipe left or right"), sub: fingerWords },
        { kind: "pinch", key: "gesture.pinch", def: "apps", name: qsTr("Pinch"), sub: qsTr("thumb and three fingers together") },
        { kind: "spread", key: "gesture.spread", def: "desktop", name: qsTr("Spread"), sub: qsTr("thumb and three fingers apart") }]

    component Small: Text { color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    // A gesture's tile (in the gallery below): the drawing on top, its name and fingers, then its control
    component Tile: Rectangle {
        id: tile
        property string kind
        property string name
        property string sub
        property bool live: card.on
        default property alias control: slot.data
        width: gallery.tileW; height: gallery.tileH
        radius: card.c.itemRadius
        color: card.c.mono ? card.c.bg : card.hue.wash
        border.width: 1; border.color: card.c.mono ? card.c.text : card.hue.border
        GestureArt {
            x: (parent.width - width) / 2; y: 12
            width: gallery.artW; height: gallery.artH
            kind: tile.kind
            fingers: card.fingers
            running: tile.live
            opacity: tile.live || card.c.mono ? 1 : 0.5     // (Mono has no greys)
            Behavior on opacity { NumberAnimation { duration: Theme.dur } }
            Accessible.role: Accessible.Graphic
            Accessible.name: tile.name + ", " + tile.sub
        }
        Column {
            x: 12; y: 12 + gallery.artH + 12
            width: parent.width - 24
            spacing: 2
            Text { width: parent.width; elide: Text.ElideRight; text: tile.name; color: card.c.text; opacity: tile.live || card.c.mono ? 1 : 0.6
                   font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideRight; text: tile.sub; color: card.c.muted; opacity: tile.live || card.c.mono ? 1 : 0.6
                   font.family: card.t.font; font.pixelSize: Theme.fs(11) }
        }
        Item { id: slot; x: 12; width: parent.width - 24; height: 30; anchors.bottom: parent.bottom; anchors.bottomMargin: 12 }
    }

    // ---- What it is, and gestures on or off ----
    Item {
        width: parent.width; height: Math.max(badge.height, head.implicitHeight, master.height) + 14
        Rectangle {
            id: badge
            width: 42; height: 42
            radius: card.c.square ? 0 : 10
            color: card.c.mono ? card.c.bg : card.hue.soft
            border.width: card.c.mono ? 1 : 0; border.color: card.c.text
            // A tiny pad with three fingertips
            Rectangle {
                anchors.centerIn: parent
                width: 26; height: 18; radius: card.c.square ? 0 : 4
                color: "transparent"; border.width: 1.5; border.color: card.c.mono ? card.c.text : card.hue.ink
                Row {
                    anchors.centerIn: parent
                    spacing: 2
                    Repeater { model: 3; delegate: Rectangle { width: 5; height: 5; radius: 2.5; color: card.c.mono ? card.c.text : card.hue.ink } }
                }
            }
        }
        Column {
            id: head
            x: badge.width + 12; anchors.verticalCenter: badge.verticalCenter
            width: parent.width - x - master.width - 20
            spacing: 1
            Text { text: qsTr("Trackpad gestures"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
            Small {
                width: parent.width
                text: card.on ? (Input.magicTrackpad ? qsTr("On the Magic Trackpad and any touchpad. Swipe with %1.").arg(card.fingerWords)
                                                     : qsTr("On the touchpad. Swipe with %1.").arg(card.fingerWords))
                              : qsTr("Off: the gestures below do nothing; two fingers still scroll.")
            }
        }
        Toggle {
            id: master
            anchors.right: parent.right; anchors.verticalCenter: badge.verticalCenter
            name: qsTr("Trackpad gestures")
            checked: card.on
            onToggled: (on) => Input.set("gestures", on)
        }
    }

    // ---- Each gesture, drawn, with what it does; and dragging with three fingers ----
    Grid {
        id: gallery
        width: parent.width
        columns: 3
        spacing: 10
        readonly property real tileW: Math.floor((width - 2 * spacing) / 3)
        readonly property real artW: Math.min(tileW - 24, 176)
        readonly property real artH: Math.round(artW * 0.6)
        readonly property real tileH: 12 + artH + 12 + nameMetrics.height + 2 + subMetrics.height + 12 + 30 + 12
        Repeater {
            model: card.gestures
            delegate: Tile {
                id: gTile
                required property var modelData
                kind: modelData.kind; name: modelData.name; sub: modelData.sub
                Dropdown {
                    visible: gTile.modelData.key !== ""
                    width: parent.width; fontSize: 12
                    enabled: card.on
                    menu: card.host ? card.host.menu : null
                    options: card.choices
                    current: card.pref(gTile.modelData.key, gTile.modelData.def)
                    onPicked: (v) => card.set(gTile.modelData.key, v)
                    Accessible.name: gTile.modelData.name
                }
                // Left and right always change the desktop
                Rectangle {
                    visible: gTile.modelData.key === ""
                    width: parent.width; height: 30
                    radius: card.c.fieldRadius
                    color: "transparent"
                    border.width: 1; border.color: card.c.mono ? card.c.text : card.c.divider
                    opacity: card.on || card.c.mono ? 1 : 0.5
                    Text {
                        anchors.verticalCenter: parent.verticalCenter; x: 10
                        width: parent.width - 20; elide: Text.ElideRight
                        text: qsTr("Next or previous desktop"); color: card.c.muted
                        font.family: card.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
        }
        // Dragging with three fingers (on or off whether gestures are)
        Tile {
            kind: "drag"
            name: qsTr("Drag with three fingers")
            sub: qsTr("Swipe gestures then use four fingers")
            live: Input.threeFingerDrag
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - dragSwitch.width - 10; elide: Text.ElideRight
                text: qsTr("No click needed"); color: card.c.muted
                font.family: card.t.font; font.pixelSize: Theme.fs(11)
            }
            Toggle {
                id: dragSwitch
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Drag with three fingers")
                checked: Input.threeFingerDrag
                onToggled: (on) => Input.set("threeFingerDrag", on)
            }
        }
    }
    FontMetrics { id: nameMetrics; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
    FontMetrics { id: subMetrics; font.family: card.t.font; font.pixelSize: Theme.fs(11) }
}
