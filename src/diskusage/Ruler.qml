import QtQuick
import Zirah.Ui
import "parts.js" as PJ

// A disk drawn as a ruler of its parts, to scale: each part's used room solid
// and the rest light, locked parts hatched with a padlock, empty space dashed.
// Tiny parts still get a sliver you can click.
Item {
    id: ruler
    property var segments: []
    property string selKey: ""
    property var changed: []                 // keys drawn with an amber dashed edge
    property bool small: false
    signal picked(var seg)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property real r: c.square ? 0 : (small ? 7 : 9)
    readonly property var widths: PJ.widths(segments, width, small)
    implicitHeight: small ? 58 : 84
    Accessible.role: Accessible.List
    Accessible.name: qsTr("The disk’s parts")

    Row {
        spacing: 2
        Repeater {
            model: ruler.segments
            delegate: Rectangle {
                id: blk
                required property var modelData
                required property int index
                readonly property var col: PJ.colors(modelData.cls, ruler.t, ruler.c)
                readonly property bool isFree: modelData.kind === "gap"
                readonly property bool on: modelData.key === ruler.selKey
                readonly property real frac: modelData.used > 0 && modelData.size > 0 ? Math.min(1, modelData.used / modelData.size) : 0
                readonly property bool first: index === 0
                readonly property bool last: index === ruler.segments.length - 1
                readonly property bool big: width >= (ruler.width < 500 ? 140 : 116)
                readonly property bool mid: !big && width >= 46
                width: ruler.widths[index] || 0
                height: ruler.height
                topLeftRadius: first ? ruler.r : 0; bottomLeftRadius: topLeftRadius
                topRightRadius: last ? ruler.r : 0; bottomRightRadius: topRightRadius
                color: isFree ? "transparent" : (modelData.locked ? col.bg : col.light)
                border.width: ruler.c.mono && !isFree ? 1 : 0
                border.color: ruler.c.text
                activeFocusOnTab: true
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.name + ", " + Parts.size(modelData.size) + (modelData.locked ? ", " + qsTr("locked") : "")
                Accessible.selected: on
                Keys.onReturnPressed: ruler.picked(modelData)
                Keys.onSpacePressed: ruler.picked(modelData)

                // The used room
                Rectangle {
                    visible: blk.frac > 0 && !blk.modelData.locked
                    width: parent.width * blk.frac; height: parent.height
                    color: blk.col.bg
                    topLeftRadius: blk.topLeftRadius; bottomLeftRadius: blk.bottomLeftRadius
                    topRightRadius: blk.frac > 0.98 ? blk.topRightRadius : 0; bottomRightRadius: topRightRadius
                }
                Hatch {
                    visible: blk.modelData.locked
                    anchors.fill: parent
                    line: ruler.c.mono ? Qt.rgba(Qt.color(ruler.c.text).r, Qt.color(ruler.c.text).g, Qt.color(ruler.c.text).b, 0.45) : Qt.rgba(1, 1, 1, 0.2)
                    leftRadius: blk.topLeftRadius; rightRadius: blk.topRightRadius
                }
                // Zirah's swap part: dots, so it doesn't read as Your files' empty room
                Hatch {
                    visible: blk.modelData.cls === "swap"
                    anchors.fill: parent
                    dots: true
                    line: ruler.c.mono ? ruler.c.text : Qt.rgba(Qt.color(blk.col.ink).r, Qt.color(blk.col.ink).g, Qt.color(blk.col.ink).b, 0.45)
                    leftRadius: blk.topLeftRadius; rightRadius: blk.topRightRadius
                }
                Hatch {
                    visible: blk.isFree
                    anchors.fill: parent
                    dashed: true
                    line: ruler.c.mono ? ruler.c.text : Qt.rgba(Qt.color(ruler.c.text).r, Qt.color(ruler.c.text).g, Qt.color(ruler.c.text).b, 0.35)
                    leftRadius: blk.topLeftRadius; rightRadius: blk.topRightRadius
                }
                // What a change would alter
                Hatch {
                    visible: ruler.changed.indexOf(blk.modelData.key) >= 0
                    anchors.fill: parent; anchors.margins: 4
                    dashed: true
                    line: ruler.c.mono ? ruler.c.text : "#F59E0B"
                }
                // Chosen
                Rectangle {
                    visible: blk.on
                    anchors.fill: parent
                    color: "transparent"
                    topLeftRadius: blk.topLeftRadius; bottomLeftRadius: blk.bottomLeftRadius
                    topRightRadius: blk.topRightRadius; bottomRightRadius: blk.bottomRightRadius
                    border.width: 3
                    border.color: ruler.c.mono ? ruler.c.text : (ruler.t.dark ? "#FFFFFF" : "#0F172A")
                }
                Column {
                    visible: blk.big
                    x: 10; width: parent.width - 20 - (blk.modelData.locked ? 18 : 0)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    // White over the used part, dark over the light rest
                    Text {
                        id: nameText
                        width: parent.width; elide: Text.ElideRight
                        text: blk.modelData.name
                        color: blk.isFree ? ruler.c.muted : (blk.modelData.locked || blk.frac * blk.width > Math.min(width, implicitWidth) + 14 ? blk.col.ink : blk.col.lightInk)
                        font.family: ruler.t.font; font.pixelSize: Theme.fs(ruler.small ? 12 : 13); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: Parts.size(blk.modelData.size) + (blk.modelData.used > 0 && !blk.modelData.locked && !ruler.small ? " · " + qsTr("%1 used").arg(Parts.size(blk.modelData.used)) : "")
                        color: blk.isFree ? ruler.c.muted : (blk.modelData.locked || blk.frac * blk.width > Math.min(width, implicitWidth) + 14 ? blk.col.ink : blk.col.lightInk)
                        opacity: 0.9
                        font.family: ruler.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Text {
                    visible: blk.mid && !blk.modelData.locked
                    anchors.centerIn: parent
                    width: parent.width - 6; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                    text: Parts.size(blk.modelData.size)
                    color: blk.isFree ? ruler.c.muted : blk.col.lightInk
                    font.family: ruler.t.font; font.pixelSize: Theme.fs(11)
                }
                PathIcon {
                    visible: blk.modelData.locked
                    x: blk.big ? parent.width - 20 : (parent.width - 14) / 2
                    y: blk.big ? 6 : (parent.height - 14) / 2
                    size: 14; lineWidth: 2.2
                    color: blk.col.ink
                    path: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"
                }
                MouseArea {
                    id: blkMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: ruler.picked(blk.modelData)
                }
                // A narrow part shows no name: its name and size in a tip
                HoverTip { target: blk; hovered: !blk.big && blkMouse.containsMouse; text: blk.Accessible.name }
            }
        }
    }
}
