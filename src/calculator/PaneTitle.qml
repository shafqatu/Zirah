import QtQuick
import Zirah.Ui

// The heading of a tab on the right: Graph, Solve, Units, Programmer.
Text {
    color: Theme.c.text
    font.family: Theme.t.font
    font.pixelSize: Theme.fs(13)
    font.weight: Font.DemiBold
    Accessible.role: Accessible.Heading
}
