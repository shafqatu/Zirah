import QtQuick
import Zirah.Ui

// A step's heading: STEP 2 OF 5, the question, a line under it
Column {
    id: head
    property string eyebrow: ""
    property string title: ""
    property string sub: ""
    property color eyebrowInk: Look.k.acc
    spacing: 3
    Text {
        text: head.eyebrow
        color: head.eyebrowInk
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.7
    }
    Text {
        text: head.title
        color: Look.k.text
        font.family: Theme.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold
    }
    Text {
        width: head.width
        text: head.sub
        visible: text !== ""
        wrapMode: Text.Wrap
        lineHeight: 1.1
        color: Look.k.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
    }
}
