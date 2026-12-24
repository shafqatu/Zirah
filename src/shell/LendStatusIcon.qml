import QtQuick
import Zirah.Ui
import Zirah.Shell

// A tone's sign in a soft circle: a tick, a warning, a cross, an i
Rectangle {
    id: dot
    property string tone: "ok"
    property int size: 22
    readonly property var tn: LendLook.tone(tone)
    width: size; height: size
    radius: LendLook.square ? 0 : size / 2
    color: tn.soft
    border.width: tn.border
    border.color: tn.ink
    PathIcon {
        anchors.centerIn: parent
        size: Math.round(dot.size * 0.62)
        lineWidth: 2.4
        color: dot.tn.ink
        path: dot.tone === "ok" ? LendLook.checkPath : dot.tone === "warn" ? LendLook.warnPath : dot.tone === "bad" ? LendLook.xPath
            : dot.tone === "info" ? LendLook.infoPath : LendLook.clockPath
    }
}
