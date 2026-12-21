import QtQuick
import Zirah.Ui

// A small heading over one of the print sheet's choices ("PAGES", "INK").
Text {
    color: Theme.c.muted
    font.family: Theme.t.font
    font.pixelSize: Theme.fs(11)
    font.weight: Font.DemiBold
    font.capitalization: Font.AllUppercase
    font.letterSpacing: 0.3
    Accessible.role: Accessible.Heading
}
