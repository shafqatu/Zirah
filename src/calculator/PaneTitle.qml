import QtQuick
import Zirah.Ui
import Zirah.Calculator
import "Look.js" as Look

// The heading of a screen on the computer's LCD: GRAPH, SOLVE, UNITS… (word: as it's said;
// the capitals are the language's own, Calc.caps)
Text {
    property string word
    text: Calc.caps(word)
    color: Look.ink(Theme.t)
    font.family: Look.lcdFont
    font.pixelSize: Theme.fs(15)
    Accessible.role: Accessible.Heading
    Accessible.name: word
}
