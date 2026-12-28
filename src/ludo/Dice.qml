import QtQuick

// The die, as the host rolled it (L5: nobody rolls their own). While it
// rolls, it shows faces for a moment; 0 is a die not rolled yet.
Item {
    id: die
    property int value: 0
    property real size: 60
    property var lu
    property bool rolling: false
    property int face: value
    width: size
    height: size
    readonly property real k: size / 60
    Accessible.role: Accessible.Graphic
    Accessible.name: value > 0 ? qsTr("Dice showing %1").arg(value) : qsTr("Dice not rolled yet")

    onValueChanged: if (value > 0) { spin.count = 0; spin.start() } else face = 0
    Timer {
        id: spin
        property int count: 0
        interval: 55
        repeat: true
        onTriggered: {
            if (++count >= 6) { stop(); die.face = die.value; return }
            die.face = 1 + Math.floor(Math.random() * 6)
        }
    }
    Rectangle {
        x: 3 * die.k; y: 5 * die.k; width: 54 * die.k; height: width
        radius: (die.lu ? die.lu.dieR : 11) * die.k
        color: die.lu ? die.lu.dieShadow : "#30000000"
    }
    Rectangle {
        id: faceRect
        x: 3 * die.k; y: 2 * die.k; width: 54 * die.k; height: width
        radius: (die.lu ? die.lu.dieR : 11) * die.k
        color: die.lu ? die.lu.die : "white"
        border.color: die.lu ? die.lu.dieLine : "#40000000"
        border.width: 2 * die.k
        rotation: spin.running ? (spin.count % 2 ? 8 : -8) : 0
        Behavior on rotation { NumberAnimation { duration: 50 } }
        Repeater {
            readonly property var pips: ({ 0: [[18, 18], [42, 18], [30, 30], [18, 42], [42, 42]], 1: [[30, 30]], 2: [[18, 18], [42, 42]],
                                           3: [[18, 18], [30, 30], [42, 42]], 4: [[18, 18], [42, 18], [18, 42], [42, 42]],
                                           5: [[18, 18], [42, 18], [30, 30], [18, 42], [42, 42]], 6: [[18, 17], [42, 17], [18, 30], [42, 30], [18, 43], [42, 43]] })
            model: pips[die.face] || []
            Rectangle {
                width: 10 * die.k; height: width; radius: width / 2
                x: (modelData[0] - 3 - 5) * die.k
                y: (modelData[1] - 1 - 2 - 5) * die.k
                color: die.lu ? die.lu.pip : "#1E293B"
                opacity: die.face === 0 ? 0.18 : 1
            }
        }
    }
}
