import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Appearance › See-through windows (0.9.7, option A of the
// board in out/see-through-097): how much of the desktop behind shows through
// Frosted's and Glass's windows, and the cards that open over them, from
// Solid (the wallpaper, softened, as USB Maker draws its window) to as clear
// as until 0.9.6. Kept in shell.json prefs "look.window" (0..100, -1 Zirah's
// own, 30%), which every app's Theme.winSee follows; without blur (on
// battery under Auto, Balanced, Basic, no GPU) nothing behind shows at all.
// The picture is drawn by the windows' own backdrop over a drawn desktop.
Card {
    id: card
    property var host
    padding: 16
    spacing: 12
    readonly property var t: Theme.t
    readonly property var prefs: Appearance.prefs || ({})
    readonly property bool glass: t.winKind === "glass"
    readonly property bool solidOnly: prefs["a11y.solid"] === true
    // The slider's clear end: the look's glass as it was until 0.9.6, in percent
    readonly property int most: Math.round(Theme.winMost * 100)
    readonly property int own: Math.round(Theme.winOwn * 100)
    readonly property int chosen: { const v = Number(prefs["look.window"]); return isNaN(v) || v < 0 ? -1 : v }
    readonly property int value: solidOnly ? 0 : Math.min(most, chosen < 0 ? own : chosen)
    readonly property bool noGpu: Appearance.effects === "Auto" && !Appearance.gpu
    readonly property bool onBattery: Appearance.effects === "Auto" && Appearance.level === "Balanced"
    function set(v) { const why = ControlPanel.setPref("look.window", v); if (why && host) host.toast(why) }

    component Small: Text { width: parent ? parent.width : 0; color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Link: Text {
        signal activated()
        color: card.c.mono ? card.c.text : card.c.accent
        font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
        font.underline: card.c.mono || linkMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: activated()
        MouseArea { id: linkMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: parent.activated() }
    }

    Row {
        spacing: 10
        Text { id: title; text: qsTr("See-through windows"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
        Text {
            anchors.baseline: title.baseline
            text: !card.glass ? qsTr("%1’s windows are solid").arg(Theme.displayName(Appearance.theme, Appearance.dark))
                : card.solidOnly ? qsTr("Solid while Reduce transparency is on (Accessibility)")
                : card.noGpu ? qsTr("Solid: no GPU to blur with")
                : card.onBattery ? qsTr("Solid on battery, until you plug in")
                : Appearance.level === "Balanced" ? qsTr("Solid while Effects is on %1").arg(qsTr("Balanced"))
                : Appearance.level === "Basic" ? qsTr("Solid while Effects is on %1").arg(qsTr("Basic", "effects"))
                : card.value === 0 ? qsTr("Solid now") : qsTr("Blurred glass now")
            color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    Item {
        width: parent.width
        height: Math.max(pic.height, side.implicitHeight)

        // A busy window behind, and a window of the look in front: its own
        // backdrop (WindowBackdrop), so what shows is what windows show
        Rectangle {
            id: pic
            width: 236; height: 148
            radius: card.c.square ? 0 : 8
            clip: true
            color: card.t.wall
            border.width: card.c.mono ? 1 : 0; border.color: card.c.text
            Wallpaper { anchors.fill: parent; anchors.margins: card.c.mono ? 1 : 0 }
            // The top bar
            Rectangle { width: parent.width; height: 9; color: card.t.barSolid; opacity: 0.92 }
            // The window behind: lines of words
            Rectangle {
                id: behind
                x: 12; y: 20; width: 128; height: 98
                radius: card.c.square ? 0 : 4
                // (Mono: its own two colours, nothing grey)
                readonly property color ink: card.c.mono ? card.c.text : card.t.dark ? "#E5E7EB" : "#1F2937"
                readonly property real faint: card.c.mono ? 1 : 0.5
                color: card.c.mono ? card.c.bg : card.t.dark ? "#1F2430" : "#FFFFFF"
                border.width: 1; border.color: card.c.mono ? card.c.text : Paint.alpha("#000000", 0.18)
                Column {
                    x: 8; y: 8; width: parent.width - 16
                    spacing: 4
                    Rectangle { width: parent.width * 0.55; height: 3; radius: 1.5; color: behind.ink; opacity: card.c.mono ? 1 : 0.85 }
                    Repeater {
                        model: [0.95, 0.8, 0.9, 0.7, 0.92, 0.85, 0.6, 0.88, 0.75, 0.9, 0.5, 0.82, 0.7]
                        delegate: Rectangle { required property real modelData; width: parent.width * modelData; height: 2; radius: 1; color: behind.ink; opacity: behind.faint }
                    }
                }
            }
            // The window in front
            Item {
                id: front
                x: 84; y: 42; width: 142; height: 96
                readonly property real r: card.t.winRadius ? Math.max(3, Math.round(card.t.winRadius * 0.55)) : 0
                Rectangle {
                    visible: card.t.hardShadow === true
                    x: 3; y: 3; width: parent.width; height: parent.height
                    color: card.c.mono ? "#000000" : Paint.alpha("#000000", 0.4)
                }
                Rectangle {
                    visible: card.t.hardShadow !== true
                    x: -1; y: 2; width: parent.width + 2; height: parent.height + 2; radius: front.r + 1
                    color: Paint.alpha("#000000", card.t.dark ? 0.35 : 0.16)
                }
                Item {
                    anchors.fill: parent
                    clip: true
                    // What's behind the window, blurred by the compositor: drawn
                    // as colours without words (only where glass lets it through)
                    Item {
                        visible: Theme.winBlend > 0
                        x: -front.x; y: -front.y; width: pic.width; height: pic.height
                        Image {
                            anchors.fill: parent
                            source: Theme.wallpaperSource
                            sourceSize: Qt.size(40, 25)
                            fillMode: Image.PreserveAspectCrop
                            smooth: true
                        }
                        Rectangle {
                            x: behind.x - 2; y: behind.y - 2; width: behind.width + 4; height: behind.height + 4; radius: behind.radius + 3
                            color: behind.color; opacity: 0.85
                            Rectangle { anchors.fill: parent; anchors.margins: 8; radius: 6; color: behind.ink; opacity: 0.12 }
                        }
                    }
                    WindowBackdrop { anchors.fill: parent; radius: front.r }
                    // Its sidebar and page, floating as in every Zirah window
                    Rectangle {
                        id: frontSide
                        x: 4; y: 13; width: 38; height: parent.height - 17
                        radius: card.c.square ? 0 : 3
                        color: card.t.sideTint
                        Column {
                            x: 4; y: 5; spacing: 5
                            Repeater {
                                model: 4
                                delegate: Rectangle { required property int index; width: 24 - 3 * (index % 2); height: 2; radius: 1; color: card.t.sideText; opacity: card.c.mono || index === 1 ? 1 : 0.4 }
                            }
                        }
                    }
                    Rectangle {
                        x: frontSide.x + frontSide.width + 4; y: 13; width: parent.width - x - 4; height: parent.height - 17
                        radius: card.c.square ? 0 : 3
                        color: card.t.cTint
                        Column {
                            x: 6; y: 6; width: parent.width - 12
                            spacing: 5
                            Rectangle { width: parent.width * 0.6; height: 3; radius: 1.5; color: card.t.cText; opacity: card.c.mono ? 1 : 0.8 }
                            Repeater {
                                model: [0.9, 0.7, 0.8]
                                delegate: Rectangle { required property real modelData; width: parent.width * modelData; height: 2; radius: 1; color: card.t.cText; opacity: card.c.mono ? 1 : 0.35 }
                            }
                            Rectangle { width: 26; height: 8; radius: card.c.square ? 0 : 4; color: card.c.mono ? card.c.text : card.c.accent }
                        }
                    }
                    // The window's buttons
                    Row {
                        x: 5; y: 4; spacing: 2
                        Repeater {
                            model: 3
                            delegate: Rectangle { width: 5; height: 5; radius: card.t.wbShape === "square" ? 0 : 2.5
                                                  color: card.t.wbFill[0] || "#CBD5E1"; border.width: card.t.wbBorder ? 1 : 0; border.color: card.t.wbBorder || "transparent" }
                        }
                    }
                }
                Rectangle { anchors.fill: parent; radius: front.r; color: "transparent"; border.width: 1; border.color: card.t.winOutline }
            }
        }

        Column {
            id: side
            x: pic.width + 20
            width: parent.width - x
            spacing: 8

            // Frosted and Glass: the slider
            Column {
                visible: card.glass
                width: parent.width
                spacing: 8
                Item {
                    width: Math.min(parent.width, 360); height: howName.implicitHeight
                    Text { id: howName; text: qsTr("How much shows through"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text {
                        anchors.right: parent.right; anchors.baseline: howName.baseline
                        text: card.value === 0 ? qsTr("Solid") : qsTr("%1% clear").arg(card.value)
                        color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                ValueSlider {
                    id: slider
                    width: Math.min(parent.width, 360)
                    from: 0; to: Math.max(5, card.most); step: 5
                    enabled: !card.solidOnly && !card.noGpu
                    value: card.value
                    name: qsTr("How see-through windows are")
                    // In steps of 5, and the look's own end, which may not be one (Glass: 54)
                    onMoved: (v) => card.set(card.most - v < 2.5 ? card.most : Math.min(card.most, Math.round(v / 5) * 5))
                }
                Item {
                    width: slider.width; height: 18
                    readonly property real ownX: 8 + (slider.width - 16) * card.own / Math.max(1, card.most)
                    Text { text: qsTr("Solid"); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5) }
                    // Zirah's own: a link back to it once something else is chosen
                    Text {
                        x: parent.ownX - width / 2
                        visible: card.own < card.most
                        text: qsTr("Zirah’s own", "how see-through windows are")
                        readonly property bool back: card.chosen >= 0 && !card.solidOnly
                        color: back ? (card.c.mono ? card.c.text : card.c.accent) : card.c.muted
                        font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.underline: back
                        font.weight: card.chosen < 0 ? Font.DemiBold : Font.Normal
                        MouseArea { anchors.fill: parent; anchors.margins: -4; enabled: parent.back; cursorShape: Qt.PointingHandCursor; onClicked: card.set(-1) }
                        Accessible.role: back ? Accessible.Button : Accessible.StaticText
                        Accessible.name: back ? qsTr("Back to Zirah’s own for windows") : text
                    }
                    Text { anchors.right: parent.right; text: qsTr("As in 0.9.6"); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5) }
                }
                Small { text: qsTr("Windows, and the cards that open from the top bar. The top bar and the dock have their own, in Desktop & Dock.") }
                Small { text: qsTr("Without blur (on battery, on Basic, without a GPU) windows show your wallpaper softened, never what’s behind them.") }
            }

            // Gel, the classic looks and Mono: their windows are solid
            Column {
                visible: !card.glass
                width: parent.width
                spacing: 10
                Small { color: card.c.text; font.pixelSize: Theme.fs(12.5); text: qsTr("Gel, the classic looks and Mono have solid windows, so there’s nothing to set here. See-through windows come with Frosted and Glass.") }
                PushButton { text: qsTr("Try Frosted"); onClicked: ControlPanel.setTheme("Frosted") }
            }
            Link { text: qsTr("Desktop & Dock…"); onActivated: if (card.host) card.host.open("desktop") }
        }
    }
}
