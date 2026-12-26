import QtQuick
import Zirah.Ui

// A tone's mark in a circle: ok (a tick), warn (a triangle), bad (a cross),
// info (an i), none (a dot), now (a ring that's being drawn: a check going on).
Rectangle {
    id: mark
    property string tone: "ok"
    property int size: 22
    readonly property var tn: DoctorLook.tone(tone === "now" ? "info" : tone)
    width: size; height: size
    radius: DoctorLook.square ? 0 : size / 2
    color: tone === "none" || tone === "now" ? "transparent" : DoctorLook.mono ? DoctorLook.ink : tn.fill
    border.width: tone === "none" || tone === "now" ? Math.max(1.5, size / 12) : 0
    border.color: tone === "now" ? tn.fill : DoctorLook.tone("none").fill
    // What the mark says, in words: for screen readers and as its tip
    readonly property string words: ({ ok: qsTr("Fine", "result"), warn: qsTr("Worth a look"), bad: qsTr("Do it today"), info: qsTr("Worth knowing"), none: qsTr("Not looked at"), now: qsTr("Looking now") })[tone] || ""
    Accessible.role: Accessible.Graphic
    Accessible.name: words
    HoverHandler { id: markHover }
    HoverTip { target: mark; hovered: markHover.hovered; text: mark.words }
    PathIcon {
        visible: mark.tone !== "none" && mark.tone !== "now"
        anchors.centerIn: parent
        size: Math.round(mark.size * 0.62)
        lineWidth: 2.6
        color: DoctorLook.mono ? DoctorLook.paper : mark.tn.on
        path: ({ ok: DoctorLook.icons.check, warn: "M12 6v7 M12 17h.01", bad: DoctorLook.icons.x, info: "M12 10v8 M12 6h.01" })[mark.tone] || ""
    }
    Rectangle {
        visible: mark.tone === "now"
        anchors.centerIn: parent
        width: mark.size * 0.36; height: width; radius: DoctorLook.square ? 0 : width / 2
        color: mark.tn.fill
        SequentialAnimation on opacity {
            running: mark.tone === "now" && !Theme.reduceMotion && mark.visible
            loops: Animation.Infinite
            NumberAnimation { from: 1; to: 0.25; duration: 700; easing.type: Easing.InOutQuad }
            NumberAnimation { from: 0.25; to: 1; duration: 700; easing.type: Easing.InOutQuad }
        }
    }
}
