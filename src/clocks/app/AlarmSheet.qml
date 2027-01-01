import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Clocks

// A new alarm, or changing one (board "New alarm"): the time (type it, scroll
// the numbers or use the arrow keys), the days, a name, one of Zirah's five
// sounds (or a song from Music), how it gets louder, the snooze, and whether
// it wakes the computer from sleep (on by default).
Item {
    id: sheet
    visible: false
    signal saved(string words)
    readonly property var t: Theme.t
    component Label: Text {
        width: 78
        color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
    }
    property var editing: null          // the alarm being changed, or null for a new one
    property int hour: 7
    property int minute: 0
    property var days: [1, 2, 3, 4, 5]
    property string name: ""
    property string sound: "harbour-bell"
    property real loud: 0.8
    property int snoozeMin: 9
    property int ringMin: 10
    property bool wake: true
    property bool skipNext: false
    property bool songs: false
    property bool playing: false
    readonly property double now: Look.now

    function open(a) {
        editing = a
        hour = a ? a.hour : 7
        minute = a ? a.minute : 0
        days = a ? a.days.slice() : [1, 2, 3, 4, 5]
        name = a ? (a.name || "") : ""
        sound = a ? a.sound : "harbour-bell"
        loud = a ? a.loud : 0.8
        snoozeMin = a ? a.snoozeMin : 9
        ringMin = a ? a.ringMin : 10
        wake = a ? a.wake : true
        skipNext = a ? !!a.skip : false
        songs = false
        visible = true
        hourIn.forceActiveFocus()
    }
    function fill(o) { for (const k in o) sheet[k] = o[k] }
    // Delete (the sheet's button, and Alarm › Delete Alarm)
    function remove() {
        if (!editing) return
        Clocks.send("deleteAlarm", { alarmId: editing.id })
        saved(qsTr("The alarm was deleted."))
        close()
    }
    function close() { stopSound(); visible = false }
    function stopSound() { if (playing) { Clocks.send("previewStop"); playing = false } }
    function toggleDay(d) {
        const x = days.slice(), i = x.indexOf(d)
        if (i >= 0) x.splice(i, 1); else x.push(d)
        x.sort()
        days = x
    }
    function sameDays(a) { return a.length === days.length && a.every((d, i) => days[i] === d) }
    // When it would ring next, worked out here as the agent does
    readonly property double nextAt: {
        const n = new Date(now)
        for (let i = 0; i <= 7; i++) {
            const d = new Date(n.getFullYear(), n.getMonth(), n.getDate() + i, hour, minute, 0, 0)
            const iso = (d.getDay() + 6) % 7 + 1
            if (d.getTime() <= now) continue
            if (days.length === 0 || days.indexOf(iso) >= 0) return d.getTime()
        }
        return 0
    }
    function save() {
        const a = { hour: hour, minute: minute, days: days, name: name.trim(), sound: sound, loud: loud, snoozeMin: snoozeMin, ringMin: ringMin, wake: wake }
        if (editing) a.id = editing.id
        Clocks.ask("saveAlarm", { alarm: a }, function (r) {
            if (r.error) return
            if (editing && skipNext) Clocks.send("skipNext", { alarmId: r.alarmId, skip: true })
            sheet.saved(qsTr("Alarm set for %1, in %2.").arg(Look.hmOf(hour, minute)).arg(Look.span(nextAt - Date.now())))
        })
        close()
    }
    function wave(id) {
        const f = ({ "harbour-bell": i => Math.exp(-(i % 11) / 3.5), "steel-chime": i => (i % 7 === 0 ? 1 : i % 7 === 1 ? 0.6 : 0.15),
                     "beacon": i => ((i % 6) < 3 ? 0.85 : 0.1), "soft-rise": i => 0.1 + 0.9 * i / 21,
                     "classic-bell": i => (Math.floor(i / 5) % 2 === 0 ? (i % 2 ? 0.95 : 0.7) : 0.08) })[id] || (i => 0.4 + 0.3 * Math.sin(i))
        let d = ""
        for (let i = 0; i < 22; i++) { const a = Math.max(0.08, Math.min(1, f(i))) * 11; d += "M" + (2 + i * 4) + " " + (13 - a).toFixed(1) + "V" + (13 + a).toFixed(1) + " " }
        return d
    }

    Keys.onEscapePressed: close()
    Rectangle { anchors.fill: parent; color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : (Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)); MouseArea { anchors.fill: parent; onClicked: sheet.close() } }
    Glass {
        id: box
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(700, parent.width - 60)
        height: Math.min(parent.height - 40, body.implicitHeight + 36)
        MouseArea { anchors.fill: parent }
        Flickable {
            anchors.fill: parent
            contentHeight: body.implicitHeight + 36
            clip: true
            boundsBehavior: Flickable.StopAtBounds
        Column {
            id: body
            x: 22; y: 18; width: box.width - 44
            spacing: 14

            Row {
                spacing: 12
                FxIcon { iconId: "clocks"; size: 34; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: sheet.editing ? qsTr("Change the alarm") : qsTr("New alarm"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                    Text { text: qsTr("Kept on this computer only. Rings even in Do Not Disturb."); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                }
            }

            // ---- the time
            Row {
                spacing: 18
                Row {
                    spacing: 6
                    Repeater {
                        model: 2
                        delegate: Row {
                            id: unit
                            required property int index
                            readonly property bool isHour: index === 0
                            spacing: 6
                            Column {
                                spacing: 2
                                PathIcon {
                                    id: upArrow
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    path: Look.icons.up; size: 14; lineWidth: 2.2; color: Theme.c.muted
                                    MouseArea { id: upMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; onClicked: unit.step(1); cursorShape: Qt.PointingHandCursor }
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Later")
                                    HoverTip { target: upArrow; hovered: upMouse.containsMouse; text: qsTr("Later") + " (Up)" }
                                }
                                Rectangle {
                                    width: 72; height: 62
                                    radius: Look.square ? 0 : 10
                                    color: Look.mono ? Look.paper : (Look.dark ? Qt.rgba(1, 1, 1, 0.06) : "#FFFFFF")
                                    border.width: input.activeFocus ? 2 : 1
                                    border.color: input.activeFocus ? Look.accentFill : Look.cardBorder
                                    TextInput {
                                        id: input
                                        anchors.centerIn: parent
                                        width: parent.width - 8
                                        horizontalAlignment: Text.AlignHCenter
                                        // (not bound to text: "2" would turn into "02" with no room for the next digit)
                                        readonly property int value: unit.isHour ? sheet.hour : sheet.minute
                                        onValueChanged: if (parseInt(text, 10) !== value) text = Look.two(value)
                                        activeFocusOnTab: true
                                        maximumLength: 2
                                        inputMethodHints: Qt.ImhDigitsOnly
                                        validator: NumberValidator { bottom: 0; top: unit.isHour ? 23 : 59 }
                                        color: Theme.c.text; selectionColor: Look.accentFill; selectedTextColor: "#FFFFFF"
                                        font.family: sheet.t.font; font.pixelSize: Theme.fs(38); font.weight: Font.DemiBold
                                        font.features: { "tnum": 1 }
                                        Accessible.name: unit.isHour ? qsTr("Hour") : qsTr("Minute")
                                        onActiveFocusChanged: if (activeFocus) selectAll()
                                        onTextEdited: {
                                            const v = parseInt(text, 10)
                                            if (isNaN(v)) return
                                            if (unit.isHour) sheet.hour = v; else sheet.minute = v
                                            if (text.length === 2 && unit.isHour) minuteIn.forceActiveFocus()
                                        }
                                        onEditingFinished: text = Look.two(value)
                                        Keys.onUpPressed: unit.step(1)
                                        Keys.onDownPressed: unit.step(-1)
                                        Keys.onReturnPressed: sheet.save()
                                        Component.onCompleted: {
                                            text = Look.two(value)
                                            if (unit.isHour) sheet.hourInput = input; else sheet.minuteInput = input
                                        }
                                    }
                                    // A click picks the whole number, so typing replaces it
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.IBeamCursor; onPressed: { input.forceActiveFocus(); input.selectAll() } }
                                    WheelHandler {
                                        // Qt on Wayland reports every wheel as a touchpad's. One step per notch
                                        // (120 of angleDelta, as Qt's spin boxes count): a touchpad sends many small events
                                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                        property real notches: 0
                                        onWheel: (ev) => {
                                            notches += ev.angleDelta.y !== 0 ? ev.angleDelta.y : ev.pixelDelta.y * 2.4
                                            while (Math.abs(notches) >= 120) {
                                                const s = notches > 0 ? 1 : -1
                                                notches -= s * 120
                                                unit.step(s)
                                            }
                                        }
                                    }
                                }
                                PathIcon {
                                    id: downArrow
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    path: Look.icons.down; size: 14; lineWidth: 2.2; color: Theme.c.muted
                                    MouseArea { id: downMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; onClicked: unit.step(-1); cursorShape: Qt.PointingHandCursor }
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Earlier")
                                    HoverTip { target: downArrow; hovered: downMouse.containsMouse; text: qsTr("Earlier") + " (Down)" }
                                }
                            }
                            Text {
                                visible: unit.isHour
                                anchors.verticalCenter: parent.verticalCenter
                                text: ":"
                                color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(34); font.weight: Font.DemiBold
                            }
                            function step(d) {
                                if (isHour) sheet.hour = (sheet.hour + d + 24) % 24
                                else sheet.minute = (sheet.minute + d + 60) % 60
                            }
                        }
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: body.width - 190
                    spacing: 6
                    Text {
                        text: sheet.nextAt ? qsTr("Rings in %1").arg(Look.span(sheet.nextAt - sheet.now)) : ""
                        color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: (sheet.nextAt ? qsTr("Next: %1 at %2.").arg(Look.longDate(sheet.nextAt)).arg(Look.hm(sheet.nextAt)) + " " : "")
                              + qsTr("Type the time, scroll the numbers, or use the arrow keys.")
                        color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Row {
                        spacing: 6
                        Repeater {
                            model: [{ label: qsTr("Once"), days: [] }, { label: qsTr("Weekdays"), days: [1, 2, 3, 4, 5] },
                                    { label: qsTr("Every day"), days: [1, 2, 3, 4, 5, 6, 7] }, { label: qsTr("Weekends"), days: [6, 7] }]
                            delegate: Rectangle {
                                required property var modelData
                                readonly property bool on: sheet.sameDays(modelData.days)
                                width: chipText.implicitWidth + 20; height: 26
                                radius: Look.square ? 0 : 13
                                color: on ? Look.accentFill : Look.tone("none").soft
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                Text { id: chipText; anchors.centerIn: parent; text: modelData.label; color: parent.on ? (Look.mono ? Look.paper : "#FFFFFF") : Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); font.weight: parent.on ? Font.Bold : Font.Medium }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: sheet.days = modelData.days.slice() }
                            }
                        }
                    }
                }
            }

            // ---- rows: a label on the left
            Row {
                spacing: 10
                Label { text: qsTr("Repeat"); anchors.verticalCenter: parent.verticalCenter }
                DayDots { days: sheet.days; editable: true; size: 28; onToggled: (d) => sheet.toggleDay(d) }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: sheet.days.length === 0 ? qsTr("Once, then it turns itself off")
                        : sheet.sameDays([1, 2, 3, 4, 5]) ? qsTr("Weekdays") : sheet.days.length === 7 ? qsTr("Every day") : sheet.sameDays([6, 7]) ? qsTr("Weekends") : ""
                    color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Row {
                spacing: 10
                Label { text: qsTr("Name"); anchors.verticalCenter: parent.verticalCenter }
                Field {
                    id: nameField
                    width: body.width - 88; height: 32
                    text: sheet.name
                    placeholder: qsTr("Work, Medicine, Train…")
                    name: qsTr("Name")
                    onEdited: sheet.name = text
                    onAccepted: sheet.save()
                }
            }
            Row {
                spacing: 10
                Label { text: qsTr("Sound"); y: 18 }
                Column {
                    spacing: 6
                    Row {
                        spacing: 8
                        Repeater {
                            model: ["harbour-bell", "steel-chime", "beacon", "soft-rise", "classic-bell"]
                            delegate: Rectangle {
                                id: tileS
                                required property var modelData
                                readonly property bool on: sheet.sound === modelData
                                width: (body.width - 88 - 32) / 5; height: 58
                                radius: Look.square ? 0 : 9
                                color: on ? Look.accentSoft : Look.tile
                                border.width: on ? 2 : 1
                                border.color: on ? (Look.mono ? Look.ink : Look.accentFill) : Look.cardBorder
                                // The sound's shape, as on the board (a stroke per beat)
                                Shape {
                                    anchors.horizontalCenter: parent.horizontalCenter; y: 6
                                    width: 90; height: 26
                                    scale: Math.min(1, (tileS.width - 12) / 90)
                                    preferredRendererType: Shape.CurveRenderer
                                    ShapePath {
                                        strokeColor: tileS.on ? Look.accent : Theme.c.muted
                                        strokeWidth: 2.2; fillColor: "transparent"
                                        capStyle: Look.square ? ShapePath.FlatCap : ShapePath.RoundCap
                                        PathSvg { path: sheet.wave(tileS.modelData) }
                                    }
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                                    text: ({ "harbour-bell": qsTr("Harbour bell"), "steel-chime": qsTr("Steel chime"), "beacon": qsTr("Beacon"), "soft-rise": qsTr("Soft rise"), "classic-bell": qsTr("Classic bell") })[tileS.modelData]
                                    color: tileS.on ? Look.accent : Theme.c.text
                                    font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: tileS.on ? Font.Bold : Font.Medium
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onClicked: { sheet.sound = tileS.modelData; Clocks.send("preview", { sound: sheet.sound, loud: Math.min(sheet.loud, 0.5) }); sheet.playing = true }
                                }
                                Accessible.role: Accessible.RadioButton
                                Accessible.checked: on
                                Accessible.name: tileS.modelData
                            }
                        }
                    }
                    Text {
                        width: body.width - 88; wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        linkColor: Look.accent
                        text: (sheet.sound.startsWith("file:") ? qsTr("Playing a song: %1.").arg(sheet.sound.split("/").pop()) + " "
                               : sheet.sound === "freedesktop" ? qsTr("The freedesktop alarm sound.") + " "
                               : qsTr("Five Zirah sounds, made for Zirah (about 40 KB each).") + " ")
                              + "<a href=\"songs\">" + qsTr("Or a song from Music…") + "</a>"
                        color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                        onLinkActivated: sheet.songs = !sheet.songs
                        MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    }
                    // Songs in Music (and the freedesktop sound), when asked
                    Rectangle {
                        visible: sheet.songs
                        width: body.width - 88; height: Math.min(150, songCol.implicitHeight + 8)
                        radius: Look.ir; color: Look.tile; border.width: 1; border.color: Look.cardBorder
                        clip: true
                        Flickable {
                            anchors.fill: parent; anchors.margins: 4
                            contentHeight: songCol.implicitHeight
                            Column {
                                id: songCol
                                width: parent.width
                                readonly property var list: sheet.songs ? [{ path: "", name: qsTr("Alarm clock (freedesktop sound theme)"), folder: "", fd: true }].concat(ClocksApp.songs()) : []
                                Repeater {
                                    model: songCol.list
                                    delegate: Rectangle {
                                        required property var modelData
                                        width: songCol.width; height: 26
                                        radius: Look.rowR
                                        color: songMouse.containsMouse ? Theme.c.hover : "transparent"
                                        Row {
                                            x: 6; anchors.verticalCenter: parent.verticalCenter; spacing: 6
                                            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[modelData.fd ? "bell" : "music"]; size: 13; color: Theme.c.muted }
                                            Text { text: modelData.name + (modelData.folder && modelData.folder !== "." ? "  · " + modelData.folder : ""); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                                        }
                                        MouseArea {
                                            id: songMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: { sheet.sound = modelData.fd ? "freedesktop" : "file:" + modelData.path; sheet.songs = false }
                                        }
                                    }
                                }
                                Text {
                                    visible: songCol.list.length <= 1
                                    x: 6; height: 24; verticalAlignment: Text.AlignVCenter
                                    text: qsTr("No songs in Music yet.")
                                    color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                            }
                        }
                    }
                }
            }
            Row {
                spacing: 10
                Label { text: qsTr("Loudness"); anchors.verticalCenter: parent.verticalCenter }
                // How it gets louder: soft at first, the loudest after 30 seconds
                Item {
                    width: 150; height: 40
                    Canvas {
                        anchors.fill: parent
                        property real loud: sheet.loud
                        onLoudChanged: requestPaint()
                        onPaint: {
                            const ctx = getContext("2d"); ctx.reset()
                            const top = 38 - 30 * loud, start = 38 - 30 * loud * 0.25
                            ctx.beginPath(); ctx.moveTo(2, start); ctx.lineTo(75, top); ctx.lineTo(148, top); ctx.lineTo(148, 39); ctx.lineTo(2, 39); ctx.closePath()
                            ctx.fillStyle = String(Look.mono ? "#FFFFFF" : Look.rgba(Look.accentFill, 0.14)); ctx.fill()
                            ctx.beginPath(); ctx.moveTo(2, start); ctx.lineTo(75, top); ctx.lineTo(148, top)
                            ctx.strokeStyle = String(Look.accentFill); ctx.lineWidth = 2; ctx.stroke()
                            ctx.strokeStyle = String(Look.cardBorder); ctx.lineWidth = 1; ctx.beginPath(); ctx.moveTo(0, 39.5); ctx.lineTo(150, 39.5); ctx.stroke()
                        }
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: body.width - 88 - 160 - 130
                    Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight   // (within its column, not over the slider)
                           text: qsTr("Starts soft, loudest (%1%) after 30 seconds").arg(Math.round(sheet.loud * 100)); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Sound turned off or very low? The alarm turns it up for itself, then puts it back."); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                }
                ValueSlider {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 120
                    from: 0.2; to: 1; value: sheet.loud
                    onMoved: (v) => sheet.loud = Math.round(v * 20) / 20
                }
            }
            Row {
                spacing: 10
                Label { text: qsTr("Snooze"); anchors.verticalCenter: parent.verticalCenter }
                Segmented {
                    anchors.verticalCenter: parent.verticalCenter
                    options: [{ label: "5", value: 5 }, { label: qsTr("9 min"), value: 9 }, { label: "10", value: 10 }, { label: "15", value: 15 }, { label: "20", value: 20 }]
                    current: sheet.snoozeMin
                    onPicked: (v) => sheet.snoozeMin = v
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.StyledText
                    linkColor: Look.accent
                    text: qsTr("Stops by itself after <a href=\"r\">%1</a> and says so.").arg(Look.plural(sheet.ringMin, qsTr("1 minute"), qsTr("%1 minutes")))
                    color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                    onLinkActivated: { const l = [1, 5, 10, 15, 20, 30]; sheet.ringMin = l[(l.indexOf(sheet.ringMin) + 1) % l.length] }
                    MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                }
            }
            // ---- waking
            Rectangle {
                width: parent.width; height: 56
                radius: Look.cardR
                readonly property var wk: Clocks.state.wake || {}
                readonly property var test: ClocksApp.lastTest || {}
                color: Look.mono ? Look.paper : Look.tone("ok").soft
                border.width: 1; border.color: Look.mono ? Look.ink : Look.rgba(Look.tone("ok").fill, 0.35)
                Rectangle {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    width: 32; height: 32; radius: Look.ir
                    readonly property var ib: Look.iconBox("#15803D")
                    color: ib.bg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                    PathIcon { anchors.centerIn: parent; path: Look.icons.laptop; size: 17; lineWidth: 2; color: parent.ib.ink }
                }
                Column {
                    x: 54; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 54 - 70
                    Text { text: qsTr("Wake the computer from sleep for this alarm"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: {
                            const tst = parent.parent.test
                            const first = tst.didSleep === undefined ? qsTr("Not tested on this computer yet.")
                                        : tst.onTime ? qsTr("This computer woke on time in the test (%1).").arg(Look.dayNames[new Date(tst.started * 1000).getDay()])
                                        : qsTr("This computer didn’t wake by itself in the test.")
                            return first + " " + qsTr("It can’t ring while it’s shut down.")
                        }
                        color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Toggle {
                    anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    checked: sheet.wake; name: qsTr("Wake the computer"); onToggled: (on) => sheet.wake = on
                }
            }
            Row {
                visible: !!sheet.editing && sheet.days.length > 0
                spacing: 8
                Toggle { checked: sheet.skipNext; name: qsTr("Skip the next one"); onToggled: (on) => sheet.skipNext = on; anchors.verticalCenter: parent.verticalCenter }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Skip the next one (a holiday, a day off)"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
            }
            Item {
                width: parent.width; height: 32
                Row {
                    spacing: 8
                    IconBtn {
                        icon: sheet.playing ? "stop" : "play"; text: sheet.playing ? qsTr("Stop the sound") : qsTr("Play the sound")
                        onClicked: {
                            if (sheet.playing) sheet.stopSound()
                            else { Clocks.send("preview", { sound: sheet.sound, loud: sheet.loud }); sheet.playing = true }
                        }
                    }
                    IconBtn {
                        visible: !!sheet.editing
                        danger: true; icon: "trash"; text: qsTr("Delete")
                        onClicked: sheet.remove()
                    }
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    IconBtn { text: qsTr("Cancel"); onClicked: sheet.close() }
                    IconBtn { primary: true; text: qsTr("Save"); onClicked: sheet.save() }
                }
            }
        }
        }
    }
    property var hourInput: null
    property var minuteInput: null
    readonly property var hourIn: QtObject { function forceActiveFocus() { if (sheet.hourInput) sheet.hourInput.forceActiveFocus() } }
    readonly property var minuteIn: QtObject { function forceActiveFocus() { if (sheet.minuteInput) sheet.minuteInput.forceActiveFocus() } }
    // "playing" ends after a while (the preview is one pass)
    Timer { interval: 9000; running: sheet.playing; onTriggered: sheet.playing = false }
}
