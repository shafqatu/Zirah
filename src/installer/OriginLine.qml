import QtQuick
import Zirah.Ui
import Zirah.Installer

// Where the package came from, as Downloads and browsers mark a download:
// "Downloaded from example.com today by Firefox · checksum matches" (the
// check in green, or amber when it was kept though it didn't match), or
// that it isn't recorded.
Item {
    id: line
    property var origin: Installer.origin
    property bool centered: false
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool known: origin.known === true
    readonly property string check: origin.check || ""
    readonly property color checkInk: origin.tone === "warn" ? Look.amber.ink : Look.ok
    function esc(s) { return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
    visible: (origin.line || "") !== ""
    width: parent ? parent.width : 300
    implicitHeight: visible ? Math.max(16, words.implicitHeight) : 0
    Row {
        x: line.centered ? Math.max(0, (line.width - width) / 2) : 0
        width: Math.min(line.width, mark.width + spacing + words.implicitWidth)
        spacing: 7
        PathIcon {
            id: mark
            y: 1
            size: 14; lineWidth: 2
            path: !line.known ? Look.icons.info : (line.check !== "" && line.origin.tone === "ok" ? Look.icons.shield : Look.icons.globe)
            color: line.check !== "" && line.origin.tone === "ok" ? Look.ok : line.c.muted
        }
        Text {
            id: words
            width: Math.min(implicitWidth, line.width - mark.width - 7)
            wrapMode: Text.Wrap
            textFormat: Text.StyledText
            text: line.esc(line.origin.line || "")
                  + (line.check !== "" ? " · <font color=\"" + line.checkInk + "\">" + line.esc(line.check) + "</font>" : "")
            color: line.known ? line.c.text : line.c.muted
            font.family: line.t.font; font.pixelSize: Theme.fs(12)
            Accessible.name: (line.origin.line || "") + (line.check !== "" ? ", " + line.check : "")
        }
    }
}
