import QtQuick
import Zirah.Ui

// The keyboard, drawn (board LendDesktop: the Keyboard tile): its keys by
// where they sit, whatever the layout, so a key is known by its place (the
// keyboard's own number for it: Linux's evdev code). `compact` draws only the
// three rows of letters, as on the tile; otherwise five rows and the arrows,
// as in the keyboard test.
//   lit:      { code: true } the keys that came
//   down:     { code: true } held now
//   stuck:    [names]        the keys that stick (warn)
Item {
    id: map
    property bool compact: false
    property real keySize: 15
    property real gap: 2
    property var lit: ({})
    property var down: ({})
    property var stuck: []
    readonly property real unit: keySize + gap

    // name: how the words say it ("E", "left Shift"); cap: what's printed on it; w: its width in keys
    readonly property var rows: compact ? letterRows : allRows
    readonly property var letterRows: [
        "QWERTYUIOP".split("").map((c, i) => ({ code: 16 + i, cap: c, name: c })),
        "ASDFGHJKL".split("").map((c, i) => ({ code: 30 + i, cap: c, name: c })),
        "ZXCVBNM".split("").map((c, i) => ({ code: 44 + i, cap: c, name: c }))
    ]
    readonly property var allRows: [
        [{ code: 41, cap: "`", name: "`" }].concat("1234567890".split("").map((c, i) => ({ code: 2 + i, cap: c, name: c })),
            [{ code: 12, cap: "-", name: "-" }, { code: 13, cap: "=", name: "=" }, { code: 14, cap: "⌫", name: qsTr("Backspace"), w: 2 }]),
        [{ code: 15, cap: qsTr("Tab"), name: qsTr("Tab"), w: 1.5 }].concat(letterRows[0],
            [{ code: 26, cap: "[", name: "[" }, { code: 27, cap: "]", name: "]" }, { code: 43, cap: "\\", name: "\\", w: 1.5 }]),
        [{ code: 58, cap: qsTr("Caps"), name: qsTr("Caps Lock"), w: 1.75 }].concat(letterRows[1],
            [{ code: 39, cap: ";", name: ";" }, { code: 40, cap: "'", name: "'" }, { code: 28, cap: qsTr("Enter"), name: qsTr("Enter"), w: 2.25 }]),
        [{ code: 42, cap: qsTr("Shift"), name: qsTr("left Shift"), w: 2.25 }].concat(letterRows[2],
            [{ code: 51, cap: ",", name: "," }, { code: 52, cap: ".", name: "." }, { code: 53, cap: "/", name: "/" },
             { code: 54, cap: qsTr("Shift"), name: qsTr("right Shift"), w: 2.75 }]),
        [{ code: 29, cap: qsTr("Ctrl"), name: qsTr("left Ctrl"), w: 1.5 }, { code: 56, cap: qsTr("Alt"), name: qsTr("left Alt"), w: 1.25 },
         { code: 57, cap: "", name: qsTr("Space"), w: 5.5 }, { code: 100, cap: qsTr("Alt"), name: qsTr("right Alt"), w: 1.25 },
         { code: 97, cap: qsTr("Ctrl"), name: qsTr("right Ctrl"), w: 1.5 },
         { code: 105, cap: "←", name: "←" }, { code: 103, cap: "↑", name: "↑" }, { code: 108, cap: "↓", name: "↓" }, { code: 106, cap: "→", name: "→" }]
    ]
    readonly property var keys: rows.reduce((all, r) => all.concat(r), [])
    function nameOf(code) { const k = keys.find((x) => x.code === code); return k ? k.name : "" }
    function has(code) { return keys.some((x) => x.code === code) }

    implicitWidth: (compact ? 10 : 15) * unit - gap
    implicitHeight: rows.length * unit - gap
    width: implicitWidth; height: implicitHeight
    Accessible.role: Accessible.Graphic
    Accessible.name: stuck.length ? qsTr("Keys that stick: %1").arg(stuck.join(", ")) : qsTr("The keyboard")

    Column {
        spacing: map.gap
        Repeater {
            model: map.rows
            delegate: Row {
                id: keyRow
                required property var modelData
                required property int index
                x: map.compact ? index * 7 : 0
                spacing: map.gap
                Repeater {
                    model: keyRow.modelData
                    delegate: Rectangle {
                        id: cap
                        required property var modelData
                        readonly property bool isStuck: map.stuck.indexOf(modelData.name) >= 0
                        readonly property bool isLit: map.lit[modelData.code] === true
                        readonly property bool isDown: map.down[modelData.code] === true
                        readonly property var warn: DoctorLook.tone("warn")
                        readonly property var ok: DoctorLook.tone("ok")
                        width: (modelData.w || 1) * map.keySize + ((modelData.w || 1) - 1) * map.gap
                        height: map.keySize
                        radius: DoctorLook.square ? 0 : Math.max(2, map.keySize * 0.14)
                        color: DoctorLook.mono ? (isStuck || isDown ? DoctorLook.ink : DoctorLook.paper)
                             : isStuck ? warn.fill : isDown ? DoctorLook.accent : isLit ? ok.soft : DoctorLook.track
                        border.width: DoctorLook.mono || (isLit && !isStuck && !isDown) ? 1 : 0
                        border.color: DoctorLook.mono ? DoctorLook.ink : ok.line
                        Text {
                            anchors.centerIn: parent
                            text: cap.modelData.cap
                            color: DoctorLook.mono ? (cap.isStuck || cap.isDown ? DoctorLook.paper : DoctorLook.ink)
                                 : cap.isStuck ? cap.warn.on : cap.isDown ? DoctorLook.onAccent : cap.isLit ? cap.ok.ink : DoctorLook.muted
                            font.family: Theme.t.font
                            font.pixelSize: Math.round(Math.max(7, map.keySize * (cap.modelData.cap.length > 1 ? 0.3 : 0.56)))
                            font.weight: Font.Bold
                        }
                    }
                }
            }
        }
    }
}
