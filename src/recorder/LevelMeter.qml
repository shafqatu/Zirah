import QtQuick
import Zirah.Ui
import Zirah.Recorder

// The segmented level meter under the waveform: twenty steps of 3 dB from
// −60 to 0 dBFS, green, then amber from −18, red from −6, with a scale.
// Lit up to the loudest channel's peak.
Item {
    id: meter
    property real level: -90            // dBFS
    property bool clipping: false
    implicitHeight: 32
    Row {
        id: segs
        width: parent.width
        height: 10
        spacing: 3
        Repeater {
            model: 20
            Rectangle {
                required property int index
                readonly property real db: -60 + index * 3
                width: (segs.width - 19 * segs.spacing) / 20
                height: 10
                radius: Tokens.square ? 0 : 1
                readonly property bool lit: db < meter.level || (meter.clipping && index === 19)
                color: lit ? (db >= -6 ? Tokens.meterRed : db >= -18 ? Tokens.meterAmber : Tokens.meterGreen) : Tokens.meterOff
                border.width: Tokens.mono ? 1 : 0
                border.color: Tokens.monoInk
            }
        }
    }
    Repeater {
        model: [{ label: "−48", at: 12 }, { label: "−24", at: 36 }, { label: "−12", at: 48 }, { label: "−6", at: 54 }, { label: "0", at: 60 }]
        Text {
            required property var modelData
            x: segs.width * modelData.at / 60 - width
            y: 14
            text: modelData.label
            color: Tokens.stageMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
        }
    }
}
