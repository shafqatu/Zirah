import QtQuick
import Zirah.Ui

// A word in a tone's colour, on the repair shop's pages: "Installed", "Updated", "Up to date".
Rectangle {
    id: pill
    property string tone: "info"
    property string text: ""
    readonly property var tn: DoctorLook.tone(tone)
    width: pillText.implicitWidth + 18; height: 22
    radius: DoctorLook.pillR
    color: DoctorLook.mono ? DoctorLook.paper : tn.soft
    border.width: DoctorLook.mono || DoctorLook.classic ? 1 : 0
    border.color: DoctorLook.mono ? DoctorLook.ink : tn.line
    Accessible.role: Accessible.StaticText
    Accessible.name: text
    Text {
        id: pillText
        anchors.centerIn: parent
        text: pill.text
        color: DoctorLook.mono ? DoctorLook.ink : pill.tn.ink
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
    }
}
