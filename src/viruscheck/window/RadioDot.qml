import QtQuick
import Zirah.Ui

Rectangle {
    property bool on: false
    width: 18; height: 18; radius: 9
    color: on ? (VirusLook.mono ? VirusLook.paper : "#FFFFFF") : Theme.c.fieldBg
    border.width: on ? 5.5 : 1.5
    border.color: VirusLook.mono ? VirusLook.ink : on ? Theme.c.accent : Theme.c.fieldBorder
}
