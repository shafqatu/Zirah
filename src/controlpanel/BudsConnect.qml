import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// "Connect AirPods" (canvas board "AirPodsDesktop", The first time): pairing in
// three pictures, for AirPods, Galaxy Buds and any other. Its own small window,
// opened from Bluetooth, from Quick settings (--page bluetooth/connect) and when
// AirPods are paired once more. They show up in the third picture by themselves;
// the code is skipped where there's none.
Window {
    id: win
    // As tall as it has to be: longer languages and larger type take more lines
    width: 920; height: Math.min(Screen.desktopAvailableHeight > 0 ? Screen.desktopAvailableHeight - 40 : 720, titleBar.height + col.implicitHeight + 38 + t.panelGap)
    minimumWidth: 640; minimumHeight: 400
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: kind === "apple" ? qsTr("Connect AirPods") : kind === "samsung" ? qsTr("Connect Galaxy Buds") : qsTr("Connect headphones")
    property string kind: "apple"
    property string wanted: ""                  // the address being paired
    signal paired(string address)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool dark: Paint.isDark(c)
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property var hue: Paint.hue("#4F46E5", t, c)
    readonly property var ink: EarbudArt.inks(t, c, dark)
    readonly property color press: c.mono ? c.text : dark ? "#818CF8" : "#4F46E5"

    function show(k) {
        if (k) kind = k
        wanted = ""
        Bluetooth.clearError()
        win.visible = true
        win.raise()
        win.requestActivate()
        if (Bluetooth.powered) Bluetooth.startDiscovery()
    }
    property bool keepLooking: false            // the Bluetooth page behind is looking too
    onVisibleChanged: if (!visible && !keepLooking) Bluetooth.stopDiscovery()
    // Nearby ones of the kind asked for first, every other after them
    readonly property var found: {
        const all = Bluetooth.nearby.filter((d) => d.named && (d.earbuds || d.kind === "headphones"))
        return all.filter((d) => d.earbuds === win.kind).concat(win.kind === "other" ? [] : all.filter((d) => d.earbuds !== win.kind)).slice(0, 3)
    }
    readonly property var done: wanted === "" ? null : Bluetooth.devices.find((d) => d.address === wanted) || null
    readonly property bool waits: wanted !== "" && done === null && Bluetooth.error === ""
    Connections {
        target: Bluetooth
        // It was off a moment ago, or the list went quiet: look again
        function onChanged() { if (win.visible && Bluetooth.powered && !Bluetooth.discovering && Bluetooth.busy === "" && win.done === null) again.start() }
    }
    Timer { id: again; interval: 1500; onTriggered: if (win.visible) Bluetooth.startDiscovery() }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: win.close()
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }
        Panel {
            x: win.t.panelGap; y: titleBar.height
            width: parent.width - 2 * x; height: parent.height - y - win.t.panelGap
            Flickable {
                id: flick
                anchors.fill: parent
                clip: true
                contentHeight: Math.max(height, col.implicitHeight + 38)
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentHeight > height
                Column {
                    id: col
                    x: 24; y: 20; width: parent.width - 48
                    spacing: 14
                    Item {
                        width: parent.width; height: Math.max(heads.implicitHeight, kinds.height)
                        Column {
                            id: heads
                            width: parent.width - kinds.width - 16
                            spacing: 2
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: win.kind === "apple" ? qsTr("Connect your AirPods") : win.kind === "samsung" ? qsTr("Connect your Galaxy Buds") : qsTr("Connect your headphones")
                                color: win.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading; Accessible.name: text
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: win.kind === "apple" ? qsTr("Once. After that they connect when you open the case or put them in.") : qsTr("Once. After that they connect when you switch them on.")
                                color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                            }
                        }
                        Segmented {
                            id: kinds
                            anchors.right: parent.right
                            options: [{ value: "apple", label: qsTr("AirPods") }, { value: "samsung", label: qsTr("Galaxy Buds") }, { value: "other", label: qsTr("Others") }]
                            current: win.kind
                            onPicked: (v) => win.kind = v
                        }
                    }
                    Grid {
                        id: steps
                        width: parent.width
                        spacing: 16
                        columns: width > 560 ? 3 : 1
                        readonly property real cell: (width - (columns - 1) * spacing) / columns
                        component Step: Column {
                            id: step
                            property int n
                            property string title
                            property string sub
                            default property alias picture: stage.data
                            width: steps.cell
                            spacing: 7
                            PageHero {
                                width: parent.width; height: 178
                                hue: "#4F46E5"; padding: 0
                                Item {
                                    id: stage
                                    width: step.width; height: 178
                                }
                                Rectangle {
                                    x: 10; y: 10; width: 24; height: 24; radius: win.c.square ? 0 : 12
                                    color: win.c.mono ? win.c.text : win.dark ? "#4F46E5" : win.hue.deep
                                    Text { anchors.centerIn: parent; text: step.n; color: win.c.mono ? win.c.bg : "#FFFFFF"; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                                }
                            }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: step.title; color: win.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: step.sub; color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.1 }
                        }
                        Step {
                            n: 1
                            title: win.kind === "other" ? qsTr("Switch them on") : qsTr("Open the case")
                            sub: win.kind === "apple" ? qsTr("Leave both AirPods in it, close to this computer.") : win.kind === "samsung" ? qsTr("Leave both in it, close to this computer.") : qsTr("Close to this computer. Earbuds: open their case and leave both in it.")
                            EarbudCase { visible: win.kind !== "other"; anchors.centerIn: parent; tall: 150; opened: true; night: win.dark; shape: win.kind === "samsung" ? "round" : "stem" }
                            Earbud { visible: win.kind === "other"; anchors.centerIn: parent; tall: 138; shape: "headset"; night: win.dark }
                        }
                        Step {
                            n: 2
                            title: win.kind === "samsung" ? qsTr("Hold the button, or both earbuds") : qsTr("Hold the button")
                            sub: win.kind === "apple" ? qsTr("It’s on the back of the case. Let go when the light blinks white. No button? Tap the front twice.")
                                : win.kind === "samsung" ? qsTr("Buds3 and newer have a button on the case. On older ones, hold a finger on both for a few seconds. Let go when the light blinks.")
                                : qsTr("Often the power button, or one on the case. Let go when a light blinks or you hear a sound.")
                            Item {
                                anchors.centerIn: parent; width: 196; height: 150
                                EarbudCase { visible: win.kind !== "other"; tall: 150; opened: true; back: true; night: win.dark }
                                Earbud { visible: win.kind === "other"; x: 43; y: 6; tall: 138; shape: "headset"; night: win.dark }
                                Item {
                                    // The button, and the finger on it
                                    x: win.kind === "other" ? 112 : 98; y: win.kind === "other" ? 100 : 108
                                    Rectangle { x: -20; y: -20; width: 40; height: 40; radius: 20; color: "transparent"; border.width: 2; border.color: win.press; opacity: 0.55 }
                                    Rectangle { x: -12; y: -12; width: 24; height: 24; radius: 12; color: win.ink.shade; border.width: 3; border.color: win.press }
                                    BudsFinger { x: -6; y: 4 }
                                }
                            }
                        }
                        Step {
                            n: 3
                            title: win.done ? qsTr("Done") : qsTr("Click Pair")
                            sub: win.done ? qsTr("“%1” is paired with this computer.").arg(win.done.name) : win.waits ? qsTr("Pairing… it takes a few seconds.")
                                : win.kind === "apple" ? qsTr("They show up here by themselves. No code to type.") : qsTr("They show up here by themselves.")
                            Column {
                                anchors.centerIn: parent
                                anchors.verticalCenterOffset: list.count > 2 ? 10 : 0
                                width: parent.width * 0.86
                                spacing: 8
                                Repeater {
                                    id: list
                                    model: win.done ? [win.done] : win.found
                                    delegate: Rectangle {
                                        id: near
                                        required property var modelData
                                        required property int index
                                        readonly property bool first: index === 0
                                        width: parent.width; height: first ? 50 : 36
                                        radius: win.c.square ? 0 : 8
                                        color: win.c.mono ? win.c.bg : win.dark ? Paint.mix(win.c.bg, "#FFFFFF", 0.06) : "#FFFFFF"
                                        border.width: first ? 2 : 1; border.color: first ? (win.c.mono ? win.c.text : win.done ? win.c.ok : win.c.accent) : win.c.cardBorder
                                        Row {
                                            x: 10; anchors.verticalCenter: parent.verticalCenter
                                            spacing: near.modelData.shape === "headset" || !near.modelData.earbuds ? 0 : -4
                                            Earbud { visible: near.first && near.modelData.shape !== "headset" && near.modelData.earbuds !== ""; tall: 28; mirrored: true; shape: near.modelData.shape || "round"; night: win.dark }
                                            Earbud { visible: near.first; tall: 28; shape: near.modelData.shape || "headset"; night: win.dark }
                                            PathIcon { visible: !near.first; size: 16; lineWidth: 2; color: win.c.muted; path: EarbudArt.icons.headphones }
                                        }
                                        Text {
                                            x: near.first ? 58 : 34; width: parent.width - x - (pairButton.visible || tick.visible ? 74 : 10); anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight
                                            text: near.modelData.name; color: near.first ? win.c.text : win.c.muted
                                            font.family: win.t.font; font.pixelSize: Theme.fs(near.first ? 12.5 : 12); font.weight: near.first ? Font.DemiBold : Font.Normal
                                        }
                                        PathIcon { id: tick; visible: win.done !== null; anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; size: 20; lineWidth: 2.6; color: win.c.mono ? win.c.text : win.c.ok; path: "M5 13l4 4L19 7" }
                                        PushButton {
                                            id: pairButton
                                            visible: win.done === null
                                            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                            height: near.first ? 26 : 24; padding: 12; fontSize: 12.5
                                            primary: near.first
                                            enabled: Bluetooth.busy === ""
                                            text: win.wanted === near.modelData.address && win.waits ? qsTr("Pairing…") : qsTr("Pair")
                                            onClicked: { Bluetooth.clearError(); win.wanted = near.modelData.address; Bluetooth.pair(near.modelData.path) }
                                        }
                                    }
                                }
                                Text {
                                    visible: list.count === 0
                                    width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                                    text: !Bluetooth.present ? qsTr("This computer has no Bluetooth.") : !Bluetooth.powered ? qsTr("Bluetooth is off.") : qsTr("Looking for them…")
                                    color: win.c.mono ? win.c.text : win.hue.ink; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                                }
                                PushButton {
                                    visible: list.count === 0 && Bluetooth.present && !Bluetooth.powered
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    primary: true; height: 28; text: qsTr("Turn it on")
                                    onClicked: Bluetooth.setPowered(true)
                                }
                            }
                        }
                    }
                    Item {
                        width: parent.width; height: Math.max(30, foot.implicitHeight)
                        Text {
                            id: foot
                            width: parent.width - close.width - 16; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap
                            text: Bluetooth.error !== "" ? Bluetooth.error : win.kind === "apple" ? qsTr("They stay paired with your iPhone too.") : qsTr("They stay paired with your phone too.")
                            color: Bluetooth.error !== "" ? win.c.bad : win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                        PushButton {
                            id: close
                            anchors.right: parent.right
                            primary: win.done !== null
                            text: win.done ? qsTr("Done") : qsTr("Cancel")
                            onClicked: { const a = win.done ? win.wanted : ""; win.close(); if (a !== "") win.paired(a) }
                        }
                    }
                }
            }
        }
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius; color: "transparent"; border.width: 1; border.color: win.t.winOutline
        }
    }
}
