import QtQuick
import Zirah.Ui

// A keyboard, drawn with the letters of the layout chosen: QWERTY, QWERTZ,
// AZERTY, Cyrillic or Greek for the layouts known here; plain keys with the
// layout's name on the space bar for the rest
Item {
    id: kb
    // A keyboard looks the same in every language: never mirrored for Urdu or Pashto
    property bool upright: true
    property string layout: "us"
    property color hue: "#0EA5E9"
    readonly property var h: Look.hue(hue)
    readonly property var letters: {
        const qwerty = ["QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"]
        const qwertz = ["QWERTZUIOP", "ASDFGHJKL", "YXCVBNM"]
        const azerty = ["AZERTYUIOP", "QSDFGHJKLM", "WXCVBN"]
        const cyr = ["ЙЦУКЕНГШЩЗ", "ФЫВАПРОЛДЖ", "ЯЧСМИТЬ"]
        const table = {
            us: qwerty, gb: qwerty, ie: qwerty, nl: qwerty, it: qwerty, es: qwerty, pt: qwerty, br: qwerty, latam: qwerty,
            dk: qwerty, no: qwerty, se: qwerty, fi: qwerty, is: qwerty, ee: qwerty, lv: qwerty, lt: qwerty, pl: qwerty,
            ro: qwerty, tr: qwerty, jp: qwerty, ca: qwerty, au: qwerty, za: qwerty, nz: qwerty, ph: qwerty, id: qwerty,
            de: qwertz, at: qwertz, ch: qwertz, cz: qwertz, sk: qwertz, hu: qwertz, si: qwertz, hr: qwertz, ba: qwertz,
            fr: azerty, be: azerty,
            ru: cyr, by: ["ЙЦУКЕНГШЎЗ", "ФЫВАПРОЛДЖ", "ЯЧСМІТЬ"], ua: ["ЙЦУКЕНГШЩЗ", "ФІВАПРОЛДЖ", "ЯЧСМИТЬ"],
            bg: ["ЯВЕРТЪУИОП", "АСДФГХЙКЛ", "ЗЬЦЖБНМ"],
            gr: [";ΣΕΡΤΥΘΙΟΠ", "ΑΣΔΦΓΗΞΚΛ", "ΖΧΨΩΒΝΜ"]
        }
        return table[layout] || ["", "", ""]
    }
    // A key's size: what fits across (ten keys and a half of offset) and down (four rows)
    readonly property real key: Math.floor(Math.min((width - 24 - 9 * 4) / 10.5, height > 0 ? (height - 24 - 3 * 4) / 4 : 1e4))
    implicitWidth: 280
    implicitHeight: plate.height

    Rectangle {
        id: plate
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width, 10.7 * kb.key + 9 * 4 + 24)
        height: 12 + 4 * kb.key + 3 * 4 + 12
        radius: Look.square ? 0 : 10
        color: Look.mono ? Look.paper : Look.dk ? Qt.rgba(1, 1, 1, 0.06) : Look.classic ? Look.mix(Theme.t.cardBg, "#000000", 0.08) : kb.h.wash
        border.width: 1
        border.color: Look.mono ? Look.ink : Look.classic ? Theme.t.cardBorder : kb.h.line
        Column {
            x: 12; y: 12
            spacing: 4
            Repeater {
                model: 3
                delegate: Row {
                    id: keyRow
                    required property int index
                    x: index * kb.key * 0.35
                    spacing: 4
                    readonly property string row: kb.letters[index]
                    Repeater {
                        model: [10, 9, 7][keyRow.index]
                        delegate: Rectangle {
                            required property int index
                            width: kb.key; height: kb.key
                            radius: Look.square ? 0 : 4
                            color: Look.mono ? Look.paper : Look.dk ? Qt.rgba(1, 1, 1, 0.1) : Look.classic ? Theme.t.cardBg : "#FFFFFF"
                            border.width: 1
                            border.color: Look.mono ? Look.ink : Look.dk ? Qt.rgba(1, 1, 1, 0.14) : Look.classic ? Theme.t.cardBorder : kb.h.line
                            // A little depth: the key's lower edge
                            Rectangle { visible: !Look.mono && !Look.dk; x: 1; y: parent.height - 2; width: parent.width - 2; height: 1; color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.12) }
                            Text {
                                anchors.centerIn: parent
                                text: keyRow.row.charAt(parent.index)
                                color: keyRow.index === 0 && parent.index < 6 ? kb.h.ink : Look.k.text
                                font.family: Theme.t.font; font.pixelSize: Math.round(kb.key * 0.45); font.weight: Font.DemiBold
                            }
                        }
                    }
                }
            }
            // The space bar, with the layout's name
            Rectangle {
                x: kb.key * 2.4
                width: kb.key * 5 + 16; height: kb.key
                radius: Look.square ? 0 : 4
                color: Look.mono ? Look.ink : Look.k.accFill
                Text {
                    anchors.centerIn: parent
                    text: kb.layout.toUpperCase()
                    color: Look.mono ? Look.paper : "#FFFFFF"
                    font.family: Theme.t.font; font.pixelSize: Math.round(kb.key * 0.42); font.weight: Font.Bold; font.letterSpacing: 1
                }
            }
        }
    }
}
