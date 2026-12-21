import QtQuick
import Zirah.Ui

// A status box in the reader or the composer: green when all is well, amber
// when Mail can't be sure, red when something is wrong. Buttons go inside.
Rectangle {
    id: banner
    property string kind: "ok"            // ok, warn, bad
    property string icon: ""
    property string title: ""
    property string body: ""
    default property alias actions: actionRow.data
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    readonly property color tone: kind === "ok" ? c.ok : (kind === "bad" ? c.bad : c.warn)
    implicitHeight: col.implicitHeight + 24
    radius: c.radius
    color: c.mono ? Theme.t.cBg : Qt.rgba(tone.r, tone.g, tone.b, kind === "ok" ? 0.08 : 0.09)
    border.width: c.mono && kind !== "ok" ? 2 : 1
    border.color: c.mono ? Theme.t.cText : Qt.rgba(tone.r, tone.g, tone.b, 0.38)
    Accessible.role: Accessible.AlertMessage
    Accessible.name: title + ". " + body

    Column {
        id: col
        x: 14; y: 12
        width: parent.width - 28
        spacing: 8
        Row {
            width: parent.width
            spacing: 8
            visible: banner.title !== ""
            PathIcon {
                visible: banner.icon !== ""
                y: Math.max(0, (titleText.height - height) / 2)
                size: 16; lineWidth: 2
                path: banner.icon
                color: banner.c.mono ? Theme.t.cText : banner.tone
            }
            Text {
                id: titleText
                width: parent.width - (banner.icon !== "" ? 24 : 0)
                text: banner.title
                wrapMode: Text.Wrap
                color: banner.c.text
                font.family: banner.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
        }
        Text {
            width: parent.width
            visible: banner.body !== ""
            text: banner.body
            wrapMode: Text.Wrap
            lineHeight: 1.2
            color: banner.c.text
            font.family: banner.t.font; font.pixelSize: Theme.fs(12)
        }
        Flow {
            id: actionRow
            width: parent.width
            spacing: 8
            visible: children.length > 0
        }
    }
}
