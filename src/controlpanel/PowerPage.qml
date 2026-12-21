import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Power & Battery (the canvas board "Users, Power & Battery,
// Keyboard & Mouse"): the battery drawn as it is now (charging, the 80%
// limit), the power mode as three gauges (a laptop has two modes: on battery
// and plugged in); what changes by itself on battery (OnBatteryCard.qml);
// when the screen goes off, the screen locks and the computer sleeps, drawn
// on a timeline (on battery and plugged in, or once on a desktop); the
// battery's health; what the lid and the power button do. Locking is
// Security Center's.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#16A34A"
    readonly property var hue: Paint.hue(hueColor, t, c)
    // The battery is read again every few seconds only while this page is open
    Component.onCompleted: { Power.watching = true; Travel.readLocks() }
    Component.onDestruction: Power.watching = false
    // What the power services say (one place to read it)
    readonly property var bat: Power.battery
    readonly property var modes: Power.modes
    readonly property bool onBattery: laptop && bat.state === "discharging"
    // A laptop has a mode on battery and one plugged in: the gauges show the one for now first
    property string side: onBattery ? "battery" : "plugged"
    onOnBatteryChanged: side = onBattery ? "battery" : "plugged"
    readonly property bool sideNow: !laptop || (side === "battery") === onBattery
    readonly property string mode: !laptop ? Power.mode : sideNow ? Power.modeNow : side === "battery" ? Power.modeBattery : Power.mode
    readonly property bool laptop: bat.present === true
    readonly property var idle: Power.idle
    readonly property int percent: Math.max(0, Math.min(100, bat.percent || 0))
    readonly property bool charging: bat.state === "charging"
    readonly property bool low: percent <= 15 && bat.state === "discharging"
    // (travelling: two minutes as well, src/travel)
    readonly property bool tripLock: Travel.away && Travel.locks.idle === true && Security.level !== "strict"
    readonly property int lockAfter: Security.level === "strict" || tripLock ? 120 : 300

    readonly property var times: [
        { value: 60, label: qsTr("1 minute") }, { value: 120, label: qsTr("2 minutes") }, { value: 300, label: qsTr("5 minutes") },
        { value: 600, label: qsTr("10 minutes") }, { value: 900, label: qsTr("15 minutes") }, { value: 1800, label: qsTr("30 minutes") },
        { value: 3600, label: qsTr("1 hour") }, { value: 7200, label: qsTr("2 hours") }, { value: 0, label: qsTr("Never") }]
    function words(secs) { return secs === 0 ? qsTr("never") : secs < 3600 ? qsTr("%1 min").arg(Math.round(secs / 60)) : qsTr("%1 h").arg(secs / 3600) }
    // The timeline's span: the longest time set, at least half an hour
    readonly property real span: Math.max(1800, idle.screenOffBattery || 0, idle.screenOffAC || 0, idle.sleepBattery || 0, idle.sleepAC || 0)

    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: page.c.divider }
    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Row2: Item {
        id: r2
        property string title
        property string sub
        property bool line: true
        default property alias control: slot.data
        width: parent ? parent.width : 0
        height: Math.max(r2Col.implicitHeight, slot.childrenRect.height) + 18
        Line { visible: r2.line }
        Column {
            id: r2Col
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - slot.childrenRect.width - 16
            spacing: 1
            Text { width: parent.width; text: r2.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
            Text { visible: r2.sub !== ""; width: parent.width; wrapMode: Text.Wrap; text: r2.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Item { id: slot; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; width: childrenRect.width; height: childrenRect.height }
    }
    component Pill: Rectangle {
        property string text
        property string tone: ""          // ok, warn, bad, or plain
        readonly property color ink: page.c.mono ? page.c.text : tone === "ok" ? page.c.ok : tone === "warn" ? page.c.warn : tone === "bad" ? page.c.bad : page.c.muted
        width: pillText.implicitWidth + 16; height: 22; radius: page.c.square ? 0 : 11
        color: page.c.mono ? page.c.bg : tone !== "" ? Paint.alpha(ink, page.t.dark ? 0.2 : 0.12) : page.c.card
        border.width: page.c.mono || tone === "" ? 1 : 0; border.color: page.c.mono ? page.c.text : page.c.cardBorder
        Text { id: pillText; anchors.centerIn: parent; text: parent.text; color: parent.tone !== "" ? parent.ink : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium }
    }
    component Tick: Rectangle {
        property bool on
        width: 16; height: 16; radius: page.c.square ? 0 : 8
        color: on ? (page.c.mono ? page.c.text : page.c.accent) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: on ? 0 : 1.5; border.color: page.c.mono ? page.c.text : Paint.alpha(page.c.text, 0.35)
        Text { anchors.centerIn: parent; visible: parent.on; text: "✓"; color: page.c.mono ? page.c.bg : page.t.onAccent; font.pixelSize: 10; font.bold: true }
    }
    // One lane of the timeline: in use, then the screen off, then asleep
    component Lane: Item {
        id: lane
        property string label
        property string glyph
        property int screenOff
        property int sleep
        width: parent ? parent.width : 0; height: 46
        readonly property real x0: 132
        readonly property real w: width - x0 - 8
        function xAt(secs) { return x0 + w * Math.sqrt(Math.max(0, Math.min(secs, page.span)) / page.span) }
        readonly property real xOff: screenOff > 0 ? xAt(screenOff) : x0 + w
        readonly property real xSleep: sleep > 0 ? Math.max(xOff, xAt(sleep)) : x0 + w
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("%1: the screen goes off after %2, it sleeps after %3, it locks after %4").arg(label).arg(page.words(screenOff)).arg(page.words(sleep)).arg(page.words(page.lockAfter))
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 7
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2; color: page.c.muted; path: lane.glyph }
            Text { anchors.verticalCenter: parent.verticalCenter; text: lane.label; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
        }
        // In use, screen off, asleep
        Rectangle { x: lane.x0; y: 14; width: lane.xOff - lane.x0; height: 12; radius: page.c.square ? 0 : 3
                    color: page.c.mono ? page.c.bg : Paint.alpha(page.hue.mid, page.t.dark ? 0.45 : 0.3); border.width: page.c.mono ? 1 : 0; border.color: page.c.text }
        Rectangle { visible: lane.screenOff > 0; x: lane.xOff; y: 14; width: lane.xSleep - lane.xOff; height: 12; radius: page.c.square ? 0 : 3
                    color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.2); border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                    // Mono: a line through it, between in use (empty) and asleep (filled)
                    Rectangle { visible: page.c.mono; anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 4; color: page.c.text } }
        Rectangle { visible: lane.sleep > 0; x: lane.xSleep; y: 14; width: lane.x0 + lane.w - lane.xSleep; height: 12; radius: page.c.square ? 0 : 3
                    color: page.c.mono ? page.c.text : page.t.dark ? "#020617" : "#1E293B" }
        // The moments, marked
        Repeater {
            model: [{ at: page.lockAfter, d: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3", tip: qsTr("Locks") },
                    { at: lane.screenOff, d: "M3 4h18v12H3z M8 20h8 M12 16v4 M7 7l10 6", tip: qsTr("Screen off") },
                    { at: lane.sleep, d: "M20 14.5A8 8 0 0 1 9.5 4 8 8 0 1 0 20 14.5z", tip: qsTr("Sleeps") }]
            delegate: Rectangle {
                required property var modelData
                required property int index
                visible: modelData.at > 0 && modelData.at <= page.span
                // The lock sits under the bar, so it shows when it's at the same time as another
                x: lane.xAt(modelData.at) - width / 2; y: index === 0 ? 30 : 20 - height / 2
                width: index === 0 ? 16 : 22; height: width; radius: page.c.square ? 0 : width / 2
                color: page.c.mono ? page.c.bg : page.c.card
                border.width: 1.5; border.color: page.c.mono ? page.c.text : index === 0 ? page.c.accent : page.hue.deep
                PathIcon { anchors.centerIn: parent; size: parent.width * 0.6; lineWidth: 2.2; color: page.c.mono ? page.c.text : index === 0 ? page.c.accent : page.hue.deep; path: modelData.d }
            }
        }
    }

    Text {
        visible: Power.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: Power.error
        color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }

    // ---- The battery, drawn; the power mode ----
    PageHero {
        width: parent.width
        hue: page.hueColor
        padding: 18
        Column {
            width: parent.width
            spacing: 16
            Item {
                width: parent.width; height: 92
                // A laptop's battery, or the plug of a desktop
                Item {
                    id: cell
                    width: page.laptop ? 168 : 88; height: 84
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.role: page.laptop ? Accessible.ProgressBar : Accessible.Graphic
                    Accessible.name: page.laptop ? qsTr("Battery %1%").arg(page.percent) : qsTr("Mains power")
                    Rectangle {
                        visible: page.laptop
                        width: parent.width - 10; height: parent.height
                        radius: page.c.square ? 0 : 14
                        color: page.c.mono ? page.c.bg : page.c.card
                        border.width: 3; border.color: page.c.mono ? page.c.text : page.hue.ink
                        Rectangle {
                            x: 7; y: 7; height: parent.height - 14
                            width: Math.max(page.c.square ? 0 : 8, (parent.width - 14) * page.percent / 100)
                            radius: page.c.square ? 0 : 8
                            color: page.c.mono ? page.c.text : page.low ? page.c.bad : page.hue.mid
                            // A highlight along the top
                            Rectangle { visible: !page.c.mono; x: 3; y: 3; width: Math.max(0, parent.width - 6); height: parent.height * 0.3; radius: page.c.square ? 0 : 5
                                        color: Paint.alpha("#FFFFFF", 0.22) }
                        }
                        // Where charging stops, with the 80% limit on
                        Rectangle {
                            visible: page.bat.limitOn === true
                            x: 7 + (parent.width - 14) * 0.8; y: 4; width: 2; height: parent.height - 8
                            color: page.c.mono ? page.c.text : page.hue.deep
                        }
                        PathIcon {
                            visible: page.charging
                            anchors.centerIn: parent
                            size: 40; lineWidth: 2.2
                            color: page.c.mono ? page.c.bg : "#FFFFFF"
                            path: "M13 3L5 13.5h6L10 21l8-10.5h-6z"
                        }
                    }
                    Rectangle { visible: page.laptop; x: parent.width - 10; y: parent.height / 2 - 14; width: 8; height: 28; radius: page.c.square ? 0 : 3; color: page.c.mono ? page.c.text : page.hue.ink }
                    Rectangle {
                        visible: !page.laptop
                        anchors.centerIn: parent
                        width: 84; height: 84; radius: page.c.square ? 0 : 42
                        color: page.c.mono ? page.c.bg : page.c.card
                        border.width: 2; border.color: page.c.mono ? page.c.text : page.hue.line
                        PathIcon { anchors.centerIn: parent; size: 44; lineWidth: 1.8; color: page.hue.ink; path: "M9 2v5 M15 2v5 M6 7h12v4a6 6 0 0 1-12 0z M12 17v5" }
                    }
                }
                Column {
                    x: cell.width + 22
                    width: parent.width - x
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    Text { text: page.laptop ? qsTr("BATTERY") : qsTr("POWER"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text {
                        text: page.laptop ? page.percent + "%" : qsTr("On mains power")
                        color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(page.laptop ? 30 : 21); font.weight: Font.DemiBold; font.features: { "tnum": 1 }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: {
                            if (!page.laptop) return qsTr("This computer runs on mains power: there’s no battery to look after.")
                            const s = page.bat.state
                            const words = s === "charging" ? qsTr("Charging") : s === "full" ? qsTr("Full", "battery") : s === "not-charging" ? qsTr("Plugged in, not charging") : qsTr("On battery")
                            return page.bat.time ? words + " · " + page.bat.time : words
                        }
                        color: page.low ? page.c.bad : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Flow {
                        visible: page.laptop
                        width: parent.width
                        spacing: 6
                        topPadding: 3
                        Pill { visible: page.bat.health > 0; text: qsTr("Health %1%").arg(page.bat.health); tone: page.bat.health < 80 ? "warn" : "ok" }
                        Pill { visible: page.bat.cycles > 0; text: qsTr("%1 charge cycles").arg(page.bat.cycles) }
                        Pill { visible: page.bat.limitOn === true; text: qsTr("Stops charging at 80%") }
                    }
                }
            }
            // The power mode, as three gauges
            Column {
                visible: page.modes.length > 0
                width: parent.width
                spacing: 8
                Item {
                    width: parent.width; height: Math.max(modeTitle.height, page.laptop ? sides.height : 0)
                    Text { id: modeTitle; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Power mode"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Segmented {
                        id: sides
                        visible: page.laptop
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        itemHeight: 24; fontSize: 12
                        options: [{ value: "battery", label: qsTr("On battery") }, { value: "plugged", label: qsTr("Plugged in") }]
                        current: page.side
                        onPicked: (v) => page.side = v
                        Accessible.name: qsTr("Power mode")
                    }
                }
                Row {
                    width: parent.width
                    spacing: 10
                    Accessible.role: Accessible.PageTabList
                    Accessible.name: qsTr("Power mode")
                    Repeater {
                        model: page.modes.map((m) => ({ value: m, label: m === "power-saver" ? qsTr("Power saver") : m === "performance" ? qsTr("Performance") : qsTr("Balanced"),
                                                         sub: m === "power-saver" ? qsTr("Cooler, lasts longer") : m === "performance" ? qsTr("Full speed always") : qsTr("Fast when needed"),
                                                         needle: m === "power-saver" ? -55 : m === "performance" ? 55 : 0 }))
                        delegate: Rectangle {
                            id: mode
                            required property var modelData
                            readonly property bool on: page.mode === modelData.value
                            width: (parent.width - (page.modes.length - 1) * 10) / page.modes.length; height: 72
                            radius: page.c.itemRadius
                            opacity: Power.busy ? 0.6 : 1
                            color: on ? (page.c.mono ? page.c.bg : Paint.alpha(page.c.accent, page.t.dark ? 0.16 : 0.07))
                                      : modeMouse.containsMouse ? Paint.mix(page.c.mono ? page.c.bg : page.c.card, page.c.text, 0.04) : (page.c.mono ? page.c.bg : page.c.card)
                            border.width: on ? 2 : 1
                            border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : page.c.cardBorder
                            // The gauge
                            Item {
                                id: gauge
                                x: 12; anchors.verticalCenter: parent.verticalCenter
                                width: 56; height: 36
                                Shape {
                                    anchors.fill: parent
                                    preferredRendererType: Shape.CurveRenderer
                                    ShapePath {
                                        strokeColor: Paint.alpha(page.c.text, 0.15); strokeWidth: 6; fillColor: "transparent"
                                        PathAngleArc { centerX: 28; centerY: 32; radiusX: 24; radiusY: 24; startAngle: 180; sweepAngle: 180 }
                                    }
                                    ShapePath {
                                        strokeColor: page.c.mono ? page.c.text : page.hue.mid; strokeWidth: 6; fillColor: "transparent"
                                        PathAngleArc { centerX: 28; centerY: 32; radiusX: 24; radiusY: 24; startAngle: 180; sweepAngle: 90 + mode.modelData.needle * 1.4 }
                                    }
                                }
                                Rectangle {
                                    x: 27; y: 14; width: 2; height: 19; radius: 1
                                    color: page.c.text
                                    transformOrigin: Item.Bottom
                                    rotation: mode.modelData.needle
                                }
                                Rectangle { x: 24; y: 29; width: 8; height: 8; radius: 4; color: page.c.text }
                            }
                            Column {
                                anchors.left: gauge.right; anchors.leftMargin: 12; anchors.right: parent.right; anchors.rightMargin: 30
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 1
                                Text { width: parent.width; elide: Text.ElideRight; text: mode.modelData.label; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: mode.on ? Font.DemiBold : Font.Medium }
                                Text { width: parent.width; elide: Text.ElideRight; text: mode.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                            }
                            Tick { on: mode.on; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter }
                            MouseArea { id: modeMouse; anchors.fill: parent; hoverEnabled: true; enabled: !Power.busy; cursorShape: Qt.PointingHandCursor; onClicked: if (!mode.on) { if (page.laptop && page.side === "battery") Power.setModeBattery(mode.modelData.value); else Power.setMode(mode.modelData.value) } }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.label
                            Accessible.checked: on
                        }
                    }
                }
                Small {
                    width: parent.width
                    text: page.side === "battery" && page.sideNow && Power.modeWhy === "low" ? qsTr("Power saver came on at %1% and stays on until you plug in. Pick another and that one stays instead.").arg(Power.saverAt)
                        : page.mode === "power-saver" ? qsTr("Power saver: slower and cooler, and the battery lasts longer.")
                        : page.mode === "performance" ? qsTr("Performance: full speed all the time; warmer, louder and hungrier.")
                        : qsTr("Balanced: full speed when an app needs it, quiet and cool otherwise.")
                }
            }
        }
    }

    // ---- What changes by itself on battery ----
    Loader {
        active: page.laptop
        visible: active
        width: parent.width
        sourceComponent: OnBatteryCard { page: page }
    }

    // ---- When it's not in use ----
    Card {
        width: parent.width
        padding: 16
        Column {
            width: parent.width
            spacing: 2
            Text { text: qsTr("When it’s not in use"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                   Accessible.role: Accessible.Heading; Accessible.name: text }
            Small { width: parent.width; text: qsTr("From the last time you touched a key or the mouse.") }
        }
        Item { width: 1; height: 10 }
        // The timeline
        Lane {
            visible: page.laptop
            label: qsTr("On battery")
            glyph: "M4 7h14a1 1 0 0 1 1 1v8a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V8a1 1 0 0 1 1-1z M22 10v4"
            screenOff: page.idle.screenOffBattery || 0
            sleep: page.idle.sleepBattery || 0
        }
        Lane {
            label: page.laptop ? qsTr("Plugged in") : qsTr("This computer")
            glyph: "M9 2v5 M15 2v5 M6 7h12v4a6 6 0 0 1-12 0z M12 17v5"
            screenOff: page.idle.screenOffAC || 0
            sleep: page.idle.sleepAC || 0
        }
        // The scale, and what the colours mean
        Item {
            id: scaleRow
            width: parent.width; height: 34
            readonly property real x0: 132
            readonly property real w: width - x0 - 8
            Repeater {
                model: [0, 60, 300, 900, 1800, 3600, 7200].filter((s) => s <= page.span)
                delegate: Text {
                    required property int modelData
                    x: scaleRow.x0 + scaleRow.w * Math.sqrt(modelData / page.span) - (modelData === 0 ? 0 : modelData >= page.span ? width : width / 2)
                    y: 0
                    text: modelData === 0 ? qsTr("idle") : page.words(modelData)
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10)
                }
            }
            Row {
                x: scaleRow.x0; y: 18
                spacing: 14
                Repeater {
                    model: [{ label: qsTr("In use"), fill: page.c.mono ? page.c.bg : Paint.alpha(page.hue.mid, page.t.dark ? 0.45 : 0.3) },
                            { label: qsTr("Screen off"), fill: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.2), line: true },
                            { label: qsTr("Asleep"), fill: page.c.mono ? page.c.text : page.t.dark ? "#020617" : "#1E293B" }]
                    delegate: Row {
                        required property var modelData
                        spacing: 5
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 14; height: 8; radius: page.c.square ? 0 : 2; color: modelData.fill; border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                    Rectangle { visible: page.c.mono && modelData.line === true; anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 3; color: page.c.text } }
                        Text { text: modelData.label; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
            }
        }
        Item { width: 1; height: 6 }
        Item {
            visible: page.laptop
            width: parent.width; height: 26
            Row {
                visible: page.laptop
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 12
                Text { width: 160; text: qsTr("On battery"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                Text { width: 160; text: qsTr("Plugged in"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            }
        }
        Repeater {
            model: [{ title: qsTr("Turn the screen off after"), sub: qsTr("The screen goes dark; a key or the mouse wakes it"), key: "screenOff" },
                    { title: qsTr("Sleep after"), sub: qsTr("Open apps and files stay as they are. Videos playing keep it awake."), key: "sleep" }]
            delegate: Row2 {
                id: idleRow
                required property var modelData
                title: modelData.title
                sub: modelData.sub
                Row {
                    spacing: 12
                    Dropdown {
                        visible: page.laptop
                        width: 160; fontSize: 12
                        menu: page.host ? page.host.menu : null
                        options: page.times
                        current: page.idle[idleRow.modelData.key + "Battery"]
                        onPicked: (v) => Power.setIdle(idleRow.modelData.key + "Battery", v)
                    }
                    Dropdown {
                        width: 160; fontSize: 12
                        menu: page.host ? page.host.menu : null
                        options: page.times
                        current: page.idle[idleRow.modelData.key + "AC"]
                        // A desktop has one column: both the same
                        onPicked: (v) => { Power.setIdle(idleRow.modelData.key + "AC", v); if (!page.laptop) Power.setIdle(idleRow.modelData.key + "Battery", v) }
                    }
                }
            }
        }
        Row2 {
            title: qsTr("Lock the screen")
            sub: page.tripLock ? qsTr("Set in Travel, until you’re home") : qsTr("Set in Security Center: 5 minutes at Standard, 2 at Strict")
            Text { text: page.lockAfter === 120 ? qsTr("After 2 minutes") : qsTr("After 5 minutes")
                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
        }
    }

    // ---- The battery's health ----
    Card {
        visible: page.laptop && (page.bat.health > 0 || page.bat.limitSupported === true)
        width: parent.width
        padding: 16
        Text { text: qsTr("Battery health"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; bottomPadding: 8
               Accessible.role: Accessible.Heading; Accessible.name: text }
        // What it holds now, against new, with 80% marked
        Item {
            visible: page.bat.health > 0
            width: parent.width; height: 58
            Accessible.role: Accessible.ProgressBar
            Accessible.name: qsTr("%1% of its original capacity").arg(page.bat.health)
            Rectangle {
                y: 8; width: parent.width; height: 14; radius: page.c.square ? 0 : 7
                color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.08)
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                Rectangle {
                    width: parent.width * Math.min(100, page.bat.health) / 100; height: parent.height; radius: parent.radius
                    color: page.c.mono ? page.c.text : page.bat.health < 80 ? page.c.warn : page.hue.mid
                }
            }
            Rectangle { x: parent.width * 0.8 - 1; y: 2; width: 2; height: 26; color: page.c.text; opacity: 0.6 }
            Text { x: parent.width * 0.8 - width / 2; y: 30; text: "80%"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
            Text { y: 30; text: page.bat.cycles > 0 ? qsTr("%1% of its original capacity · %2 charge cycles").arg(page.bat.health).arg(page.bat.cycles)
                                                     : qsTr("%1% of its original capacity").arg(page.bat.health)
                   color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
        }
        Small {
            visible: page.bat.health > 0
            width: parent.width; bottomPadding: 6
            text: page.bat.health < 80 ? qsTr("It runs out noticeably sooner than when it was new; a new battery would help")
                                       : qsTr("Below 80% a battery runs out noticeably sooner; that’s when to think about a new one")
        }
        Row2 {
            visible: page.bat.limitSupported === true
            line: page.bat.health > 0
            title: qsTr("Stop charging at 80%")
            sub: qsTr("A battery that isn’t kept full lasts more years.")
            Toggle { name: qsTr("Stop charging at 80%"); checked: page.bat.limitOn === true; enabled: !Power.busy; onToggled: (on) => Power.setChargeLimit(on) }
        }
    }

    // ---- The lid and the power button ----
    Card {
        width: parent.width
        padding: 16
        Row2 {
            visible: Power.hasLid
            line: false
            title: qsTr("When the lid closes")
            sub: qsTr("With a monitor plugged in, it keeps working")
            Dropdown {
                width: 220; fontSize: 12
                enabled: !Power.busy
                menu: page.host ? page.host.menu : null
                options: [{ value: "sleep", label: qsTr("Sleep") }, { value: "lock", label: qsTr("Lock the screen") }, { value: "nothing", label: qsTr("Do nothing") }]
                current: Power.lid
                onPicked: (v) => Power.setLid(v)
            }
        }
        Row2 {
            line: Power.hasLid
            title: qsTr("When the power button is pressed")
            sub: qsTr("Holding it down always turns the computer off")
            Dropdown {
                width: 220; fontSize: 12
                enabled: !Power.busy
                menu: page.host ? page.host.menu : null
                options: [{ value: "menu", label: qsTr("Show the power menu") }, { value: "sleep", label: qsTr("Sleep") }, { value: "shutdown", label: qsTr("Shut down") }]
                current: Power.powerButton
                onPicked: (v) => Power.setPowerButton(v)
            }
        }
    }
}
