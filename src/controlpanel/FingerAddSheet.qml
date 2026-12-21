import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// "Add a finger" (canvas board "Fingerprints", step Add a finger): pick the
// finger on the hands, name it if you like, then touch, lift and touch again
// while the print fills in ridge by ridge and the ring counts the touches the
// reader asks for. Starting asks your password on the shell's card (never a
// finger). A touch that was too quick says so and doesn't count.
Item {
    id: sheet
    property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: Paint.hue("#A855F7", t, c)
    readonly property color accent: c.mono ? "#000000" : t.dark ? "#A78BFA" : "#9333EA"
    readonly property var st: Fingers.status
    readonly property var have: (st.fingers || []).map((f) => f.finger)
    property bool shown: false
    property string picked: ""
    readonly property string state_: Fingers.enrollState      // idle, asking, touch, done, failed
    readonly property int stages: Math.max(1, Fingers.enrollStages || (st.reader || {}).stages || 5)
    readonly property int stage: Math.min(Fingers.enrollStage, stages)
    readonly property var lastTouch: Fingers.touches.length ? Fingers.touches[Fingers.touches.length - 1] : null
    parent: host ? host.contentItem : sheet.parent
    anchors.fill: parent
    z: 120
    visible: shown

    function open() {
        picked = ""
        for (const f of ["right-index-finger", "left-index-finger", "right-middle-finger", "left-middle-finger", "right-thumb", "left-thumb"])
            if (have.indexOf(f) < 0) { picked = f; break }
        nameField.text = ""
        shown = true
    }
    // A picture for the docs: the finger the sample is adding
    function openSample() {
        picked = Fingers.enrollFinger || "right-middle-finger"
        nameField.text = Fingers.fingerLabel(picked)
        shown = true
    }
    function close() {
        if (state_ === "touch" || state_ === "asking") Fingers.stopEnroll()
        else Fingers.resetEnroll()
        shown = false
    }
    function retryText(result) {
        return ({ "enroll-swipe-too-short": qsTr("too quick: hold it a moment"),
                  "enroll-finger-not-centered": qsTr("off-centre: put it in the middle"),
                  "enroll-remove-and-retry": qsTr("lift your finger and touch again"),
                  "enroll-retry-scan": qsTr("didn’t read: touch again") })[result] || qsTr("didn’t count: touch again")
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(880, parent.width - 48)
        height: col.implicitHeight + 40
        focus: sheet.shown
        Keys.onEscapePressed: sheet.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Add a finger")
        Column {
            id: col
            x: 22; y: 20
            width: parent.width - 44
            spacing: 14
            Row {
                width: parent.width
                spacing: 12
                Rectangle {
                    width: 36; height: 36; radius: sheet.c.square ? 0 : 9
                    color: sheet.c.mono ? "#FFFFFF" : sheet.hue.soft; border.width: sheet.c.mono ? 1 : 0; border.color: "#000000"
                    PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2; color: sheet.hue.ink
                               path: "M12 10.8v4.2 M9.2 9.6a2.9 2.9 0 0 1 5.6 0v6.2 M14.8 18.6a6.6 6.6 0 0 1-.7 1.7 M6.6 15.2V9.8a5.4 5.4 0 0 1 10.8 0v2.4 M9.2 13.4v2.8a5 5 0 0 0 1.4 3.4 M4 12.4V9.8a8 8 0 0 1 16 0v3 M5.8 4.6a10.2 10.2 0 0 1 12.4 0" }
                }
                Column {
                    width: parent.width - 48 - passChip.width - 12
                    Text { text: qsTr("Add a finger"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: qsTr("Pick the finger on the hands, then touch, lift and touch again until the print is full.")
                           color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                }
                Rectangle {
                    id: passChip
                    visible: sheet.state_ === "touch" || sheet.state_ === "done"
                    width: passText.implicitWidth + 30; height: 24; radius: sheet.c.square ? 0 : 12
                    color: sheet.c.mono ? "#FFFFFF" : Paint.alpha(sheet.c.ok, 0.14); border.width: sheet.c.mono ? 1 : 0; border.color: "#000000"
                    Row { anchors.centerIn: parent; spacing: 5
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.4; path: "M5 12.5l4.5 4.5L19 7.5"; color: sheet.c.mono ? "#000000" : sheet.c.ok }
                        Text { id: passText; text: qsTr("Your password was asked first"); color: sheet.c.mono ? "#000000" : sheet.c.ok; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) } }
                }
            }

            Row {
                width: parent.width
                spacing: 16
                // ---- 1–3: which finger, its name, where the reader is ----
                Column {
                    id: left
                    width: 330
                    spacing: 10
                    Text { text: qsTr("1 · Which finger"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Rectangle {
                        width: parent.width; height: 176
                        radius: sheet.c.square ? 0 : 9
                        color: sheet.c.card; border.width: 1; border.color: sheet.c.cardBorder
                        FingerHands {
                            x: 13; y: 8
                            width: 304; height: 140
                            pickable: sheet.state_ === "idle" || sheet.state_ === "failed"
                            states: {
                                const s = {}
                                for (const f of sheet.have) s[f] = "have"
                                if (sheet.picked !== "") s[sheet.picked] = "pick"
                                return s
                            }
                            onPicked: (f) => { if (sheet.have.indexOf(f) < 0) sheet.picked = f }
                        }
                        Row {
                            x: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                            spacing: 12
                            Row { spacing: 5
                                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 9; height: 9; radius: 5; color: sheet.accent }
                                Text { text: qsTr("Set up", "done"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5) } }
                            Row { spacing: 5
                                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 9; height: 9; radius: 5; color: "transparent"; border.width: 1.5; border.color: sheet.accent }
                                Text { text: sheet.picked !== "" ? qsTr("Adding now: %1").arg(Fingers.fingerLabel(sheet.picked).toLowerCase()) : qsTr("Pick one")
                                       color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5) } }
                        }
                    }
                    Row { spacing: 6
                        Text { text: qsTr("2 · Its name"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { text: qsTr("(only for you)"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) } }
                    Field {
                        id: nameField
                        width: parent.width
                        name: qsTr("Its name")
                        placeholder: sheet.picked !== "" ? Fingers.fingerLabel(sheet.picked) : ""
                        input.enabled: sheet.state_ === "idle" || sheet.state_ === "failed"
                    }
                    Text { text: qsTr("3 · Where the reader is"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Rectangle {
                        width: parent.width; height: 64
                        radius: sheet.c.square ? 0 : 9
                        color: sheet.c.card; border.width: 1; border.color: sheet.c.cardBorder
                        Row {
                            anchors.verticalCenter: parent.verticalCenter; x: 12
                            spacing: 12
                            // a laptop seen from above, the reader lit
                            Item {
                                width: 64; height: 40
                                Rectangle { width: 64; height: 28; radius: 3; color: sheet.c.mono ? "#FFFFFF" : sheet.t.dark ? "#3F3F46" : "#E2E8F0"; border.width: 1; border.color: sheet.c.mono ? "#000000" : "#475569"
                                    Rectangle { x: 4; y: 3; width: 56; height: 20; color: sheet.c.mono ? "#000000" : "#1E293B" } }
                                Rectangle { y: 28; width: 64; height: 12; radius: 2; color: sheet.c.mono ? "#FFFFFF" : sheet.t.dark ? "#52525B" : "#CBD5E1"; border.width: 1; border.color: sheet.c.mono ? "#000000" : "#475569"
                                    Rectangle { x: 54; y: 3; width: 6; height: 6; radius: 3; color: sheet.accent } }
                            }
                            Column {
                                width: left.width - 64 - 36
                                anchors.verticalCenter: parent.verticalCenter
                                Text { text: (st.reader || {}).name || qsTr("The fingerprint reader"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; width: parent.width; elide: Text.ElideRight }
                                Text { width: parent.width; wrapMode: Text.Wrap
                                       text: (st.reader || {}).scanType === "swipe" ? qsTr("Slide your finger across it, slowly.") : qsTr("Rest your finger flat on it; don’t press.")
                                       color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                }

                // ---- 4: touch, lift, touch again ----
                Rectangle {
                    width: parent.width - left.width - 16
                    height: left.height
                    radius: sheet.c.square ? 0 : 12
                    color: sheet.c.mono ? "#FFFFFF" : sheet.hue.wash
                    border.width: 1; border.color: sheet.c.mono ? "#000000" : sheet.hue.border
                    Text { x: 14; y: 12; text: qsTr("4 · Touch, lift, touch again"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Item {
                        id: ring
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 34
                        width: 176; height: 176
                        // One arc per touch the reader asks for
                        Repeater {
                            model: sheet.stages
                            delegate: Shape {
                                required property int index
                                anchors.fill: parent
                                preferredRendererType: Shape.CurveRenderer
                                readonly property real gap: Math.min(10, 120 / sheet.stages)
                                ShapePath {
                                    strokeWidth: 7
                                    capStyle: sheet.c.square ? ShapePath.FlatCap : ShapePath.RoundCap
                                    fillColor: "transparent"
                                    strokeColor: index < sheet.stage ? sheet.accent : (sheet.c.mono ? Qt.rgba(0, 0, 0, 0.15) : sheet.t.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.10))
                                    PathAngleArc {
                                        centerX: 88; centerY: 88; radiusX: 84; radiusY: 84
                                        startAngle: -90 + index * 360 / sheet.stages + gap / 2
                                        sweepAngle: 360 / sheet.stages - gap
                                    }
                                }
                            }
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: 150; height: 150; radius: 75
                            color: sheet.c.mono ? "#FFFFFF" : sheet.t.dark ? Qt.rgba(0, 0, 0, 0.25) : "#FFFFFF"
                            FingerPrint {
                                anchors.centerIn: parent
                                width: 130; height: 130
                                lineWidth: 1.8
                                count: 13
                                done: sheet.state_ === "done" ? 13 : Math.round(13 * sheet.stage / sheet.stages)
                                onInk: sheet.accent
                                offInk: sheet.c.mono ? Qt.rgba(0, 0, 0, 0.22) : sheet.t.dark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.13)
                            }
                        }
                    }
                    Column {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: ring.bottom; anchors.topMargin: 10
                        width: parent.width - 28
                        spacing: 6
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: sheet.state_ === "asking" ? qsTr("Type your password on the card that opened")
                                : sheet.state_ === "done" ? qsTr("Done: “%1” is set up").arg(nameField.text || Fingers.fingerLabel(sheet.picked))
                                : sheet.state_ === "touch" ? (sheet.lastTouch && sheet.lastTouch.ok ? qsTr("Lift your finger, then touch again") : qsTr("Touch the reader"))
                                : qsTr("Press Start, then touch the reader")
                            color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: qsTr("%1 of %2 touches · move it a little each time, so the edges get in too").arg(sheet.stage).arg(sheet.stages)
                            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                        }
                        // Every touch, the ones that didn't count too
                        Flow {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Math.min(parent.width, (sheet.stages + 2) * 21)
                            spacing: 5
                            Repeater {
                                model: Math.max(sheet.stages, Fingers.touches.length) + (sheet.state_ === "done" ? 0 : 1)
                                delegate: Rectangle {
                                    required property int index
                                    readonly property var touch: index < Fingers.touches.length ? Fingers.touches[index] : null
                                    width: 16; height: 16; radius: sheet.c.square ? 0 : 4
                                    color: !touch ? "transparent" : touch.ok ? (sheet.c.mono ? "#000000" : sheet.hue.soft) : (sheet.c.mono ? "#FFFFFF" : Paint.alpha(sheet.c.warn, 0.18))
                                    border.width: !touch || !touch.ok ? 1 : 0
                                    border.color: !touch ? (sheet.c.mono ? "#000000" : Paint.alpha(sheet.c.text, 0.25)) : sheet.c.warn
                                    PathIcon { anchors.centerIn: parent; visible: !!parent.touch; size: 10; lineWidth: 2.6
                                               path: parent.touch && parent.touch.ok ? "M5 12.5l4.5 4.5L19 7.5" : "M12 6v6l4 2"
                                               color: parent.touch && parent.touch.ok ? (sheet.c.mono ? "#FFFFFF" : sheet.hue.ink) : sheet.c.warn }
                                }
                            }
                        }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: sheet.state_ === "touch" && sheet.lastTouch !== null && !sheet.lastTouch.ok
                            width: warnText.implicitWidth + 24; height: 24; radius: sheet.c.square ? 0 : 12
                            color: sheet.c.mono ? "#FFFFFF" : Paint.alpha(sheet.c.warn, 0.14)
                            border.width: 1; border.color: sheet.c.mono ? "#000000" : sheet.c.warn
                            Text { id: warnText; anchors.centerIn: parent
                                   text: sheet.lastTouch ? qsTr("Touch %1 was %2").arg(Fingers.touches.length).arg(sheet.retryText(sheet.lastTouch.result)) : ""
                                   color: sheet.c.mono ? "#000000" : sheet.c.warn; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                        }
                    }
                }
            }

            Text {
                visible: Fingers.error !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: Fingers.error
                color: sheet.c.bad; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            }
            Item {
                width: parent.width; height: 34
                Text {
                    width: parent.width - buttons.width - 16
                    anchors.verticalCenter: parent.verticalCenter
                    wrapMode: Text.Wrap
                    text: (st.reader || {}).onChip ? qsTr("The print stays on the reader’s own chip. Zirah keeps only which finger it is and its name.")
                                                   : qsTr("The reader’s service keeps the print’s ridge points on this computer, readable only by the system. Zirah keeps which finger it is and its name.")
                    color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                }
                Row {
                    id: buttons
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { text: sheet.state_ === "done" ? qsTr("Close") : qsTr("Cancel"); onClicked: sheet.close() }
                    PushButton {
                        visible: sheet.state_ !== "done"
                        primary: true
                        text: sheet.state_ === "idle" || sheet.state_ === "failed" ? qsTr("Start") : qsTr("Done")
                        enabled: (sheet.state_ === "idle" || sheet.state_ === "failed") && sheet.picked !== ""
                        onClicked: Fingers.enroll(sheet.picked, nameField.text.trim() !== "" ? nameField.text.trim() : Fingers.fingerLabel(sheet.picked))
                    }
                    PushButton { visible: sheet.state_ === "done"; primary: true; text: qsTr("Done"); onClicked: sheet.close() }
                }
            }
        }
    }
}
