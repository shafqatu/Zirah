import QtQuick
import Zirah.Ui

// MokManager's screen as the firmware draws it (Debian's shim, measured from
// QEMU screenshots on 3 Dec 2026): dark blue behind a thin grey frame, the
// title centred at the top, the menu in a thin grey box in the middle with
// each line centred and the chosen one on a black bar, all text and lines
// the same grey. It fills its parent: the big screen on the Secure Boot
// step, the small ones in the steps below it, the tiny one on Done.
//   items:  the menu, [[label, chosen], …]
//   lines:  text under the title (Select Key's three lines)
//   centre: one line in the middle instead of a menu ("Press any key …")
//   corner: bottom left ("Booting in 10 seconds")
//   field:  a password box instead of a menu ("Password:")
Item {
    id: scr
    property string title: ""
    property var items: []
    property var lines: []
    property string centre: ""
    property string corner: ""
    property string field: ""
    property real fontSize: 12
    readonly property var m: Look.mok
    readonly property real fs: Math.max(5, fontSize)
    readonly property real inset: Math.max(2, Math.round(fs * 0.3))
    clip: true

    Rectangle { anchors.fill: parent; color: scr.m.bg }
    // The frame around the whole screen
    Rectangle {
        anchors.fill: parent
        anchors.margins: scr.inset
        color: "transparent"
        border.width: 1
        border.color: scr.m.ink
    }
    Text {
        id: titleText
        visible: scr.title !== ""
        anchors.horizontalCenter: parent.horizontalCenter
        y: scr.inset + Math.round(scr.fs * 0.55)
        text: scr.title
        color: scr.m.ink
        font.family: Look.k.mono; font.pixelSize: Math.round(scr.fs)
    }
    Column {
        visible: scr.lines.length > 0
        anchors.horizontalCenter: parent.horizontalCenter
        y: titleText.y + titleText.height + Math.round(scr.fs * 0.9)
        spacing: Math.round(scr.fs * 0.15)
        Repeater {
            model: scr.lines
            delegate: Text {
                required property string modelData
                anchors.horizontalCenter: parent.horizontalCenter
                text: modelData
                color: scr.m.ink
                font.family: Look.k.mono; font.pixelSize: Math.round(scr.fs * 0.85)
            }
        }
    }
    // The menu: its box as wide as the longest line, the chosen line's bar a
    // little wider than the box, as the firmware draws it
    Text {
        id: widest
        visible: false
        text: {
            let w = ""
            for (const it of scr.items) if (it[0].length > w.length) w = it[0]
            return w
        }
        font.family: Look.k.mono; font.pixelSize: Math.round(scr.fs)
    }
    Rectangle {
        id: box
        visible: scr.items.length > 0
        readonly property real padX: Math.round(scr.fs * 0.7)
        readonly property real lineH: Math.round(scr.fs * 1.5)
        width: Math.min(scr.width - 4 * scr.inset, widest.implicitWidth + 2 * padX)
        height: scr.items.length * lineH + Math.round(scr.fs * 0.9)
        anchors.centerIn: parent
        anchors.verticalCenterOffset: scr.lines.length > 0 ? Math.round(scr.fs * 1.2) : 0
        color: "transparent"
        border.width: 1
        border.color: scr.m.ink
        Column {
            x: 0; y: Math.round(scr.fs * 0.45)
            width: parent.width
            Repeater {
                model: scr.items
                delegate: Item {
                    required property var modelData
                    width: box.width; height: box.lineH
                    Rectangle {
                        visible: parent.modelData[1] === true
                        x: -Math.max(1, Math.round(scr.fs * 0.15)); y: Math.round(box.lineH * 0.06)
                        width: parent.width - 2 * x; height: Math.round(box.lineH * 0.88)
                        color: scr.m.selBg
                    }
                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 4
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        text: parent.modelData[0]
                        color: parent.modelData[1] === true ? scr.m.selInk : scr.m.ink
                        font.family: Look.k.mono; font.pixelSize: Math.round(scr.fs)
                    }
                }
            }
        }
    }
    // "Press any key to perform MOK management"
    Text {
        visible: scr.centre !== ""
        anchors.centerIn: parent
        width: parent.width - 4 * scr.inset
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: scr.centre
        color: scr.m.ink
        font.family: Look.k.mono; font.pixelSize: Math.round(scr.fs)
    }
    // The password box, and the bracket under it where the typing shows
    Item {
        visible: scr.field !== ""
        anchors.centerIn: parent
        width: Math.min(scr.width - 4 * scr.inset, Math.round(scr.fs * 12.5)); height: Math.round(scr.fs * 3.4)
        Rectangle {
            width: parent.width; height: Math.round(scr.fs * 2.4)
            color: "transparent"
            border.width: 1; border.color: scr.m.ink
            Text {
                x: Math.round(scr.fs * 0.7); anchors.verticalCenter: parent.verticalCenter
                text: scr.field
                color: scr.m.ink
                font.family: Look.k.mono; font.pixelSize: Math.round(scr.fs)
            }
        }
        Rectangle {
            x: (parent.width - width) / 2; y: Math.round(scr.fs * 2.4) + Math.round(scr.fs * 0.5)
            width: Math.round(scr.fs * 3.2); height: 1; color: scr.m.ink
            Rectangle { width: 1; height: Math.round(scr.fs * 0.5); y: -height + 1; color: scr.m.ink }
            Rectangle { x: parent.width - 1; width: 1; height: Math.round(scr.fs * 0.5); y: -height + 1; color: scr.m.ink }
        }
    }
    Text {
        visible: scr.corner !== ""
        x: scr.inset + Math.round(scr.fs * 0.6)
        anchors.bottom: parent.bottom; anchors.bottomMargin: scr.inset + Math.round(scr.fs * 0.5)
        text: scr.corner
        color: scr.m.ink
        font.family: Look.k.mono; font.pixelSize: Math.round(scr.fs)
    }
}
