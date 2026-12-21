import QtQuick
import Zirah.Ui

// A small heading in the inspector: PAGE, STYLE, COMMENTS · 3.
Text {
    color: Theme.t.cMuted
    font.family: Theme.t.font
    font.pixelSize: Theme.fs(11)
    font.weight: Font.DemiBold
    font.capitalization: Font.AllUppercase
    font.letterSpacing: 0.3
    elide: Text.ElideRight
    Accessible.role: Accessible.Heading
}
