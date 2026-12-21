import QtQuick
import Zirah.Ui
import Zirah.Shell

// At the top of a locker app's menu in the dock: what it did today, in four
// numbers (Diary.today; the canvas board LockerDiary, "From the dock").
Item {
    id: peek
    property string name: ""
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property var d: Diary.today
    implicitHeight: col.implicitHeight + 14

    function ink(h) { return mono ? t.text : t.dark ? Qt.lighter(h, 1.35) : t.style === "unix" ? Qt.darker(h, 1.5) : Qt.color(h) }
    function spent(s) { return s <= 0 ? Say.number(0) : s < 60 ? qsTr("%1 s").arg(Say.number(s)) : s < 3600 ? qsTr("%1 min").arg(Say.number(Math.round(s / 60))) : qsTr("%1 h").arg(Say.number(Math.round(s / 3600))) }
    readonly property bool camera: (d.camera || 0) > 0
    readonly property bool known: (d.key || "") !== ""
    readonly property var tiles: [
        { icon: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6", hue: "#16A34A", value: known ? Say.number(d.files || 0) : "–", label: d.files === 1 ? qsTr("file") : qsTr("files") },
        { icon: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z", hue: "#0891B2", value: known ? Say.number(d.sites || 0) : "–", label: d.sites === 1 ? qsTr("site") : qsTr("sites") },
        { icon: camera ? "M3 7h12v10H3z M15 11l6-3v8l-6-3z" : "M12 3a3 3 0 0 0-3 3v5a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3z M6 11a6 6 0 0 0 12 0 M12 17v4", hue: "#EA580C",
          value: known ? spent(camera ? d.camera : d.mic || 0) : "–", label: camera ? qsTr("camera") : qsTr("microphone") },
        { icon: "M14.5 4a5 5 0 1 0 0 10a5 5 0 1 0 0-10z M11 12.5L4 19.5V21h3v-2h2v-2h2l1.5-1.5", hue: "#7C3AED", value: known ? Say.number(d.passwords || 0) : "–", label: qsTr("password") }]

    Column {
        id: col
        x: 9; y: 6
        width: parent.width - 18
        spacing: 9
        Text {
            width: parent.width; elide: Text.ElideRight
            textFormat: Text.PlainText
            text: qsTr("%1 today").arg(peek.name)
            color: peek.t.text; font.family: peek.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold
        }
        Row {
            width: parent.width
            spacing: 5
            Repeater {
                model: peek.tiles
                delegate: Rectangle {
                    id: tile
                    required property var modelData
                    width: (col.width - 15) / 4
                    height: tileCol.implicitHeight + 15
                    radius: peek.t.popRadius > 0 ? 6 : 0
                    color: peek.mono ? "transparent" : Qt.alpha(peek.t.text, 0.05)
                    border.width: 1
                    border.color: peek.mono ? peek.t.text : Qt.alpha(peek.t.text, 0.09)
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.value + " " + modelData.label
                    Column {
                        id: tileCol
                        y: 8
                        width: parent.width
                        spacing: 2
                        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 15; lineWidth: 2; path: tile.modelData.icon; color: peek.ink(tile.modelData.hue) }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 9; text: tile.modelData.value; color: peek.t.text; font.family: peek.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                        Text { width: parent.width - 2; x: 1; horizontalAlignment: Text.AlignHCenter; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 8; text: tile.modelData.label; color: peek.t.muted; font.family: peek.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
            }
        }
    }
}
