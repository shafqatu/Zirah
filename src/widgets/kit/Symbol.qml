import QtQuick
import Zirah.Ui

// One of the symbols widgets and plugins may use (Zirah.Ui BarItems.symbols:
// tomato, timer, clock, star, heart, sun, moon, cloud, rain, snow, music,
// book, cup, ball, leaf, flag, bolt, home, chart, check, pause, play, skip,
// plus, minus, bell-off, puzzle). Any other name draws the puzzle piece.
PathIcon {
    property string name: ""
    size: 16
    color: Look.ink
    lineWidth: Look.mono ? 2 : 1.8
    path: BarItems.symbolPath(name)
    Accessible.ignored: true
}
