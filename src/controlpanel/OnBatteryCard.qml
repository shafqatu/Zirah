import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Power & Battery › On battery: what Zirah does by itself while a laptop
// runs on its battery. The laptop drawn twice, plugged in and on battery,
// with your wallpaper: each switch below changes the second picture at once.
// Under them the battery itself, with the part where Power saver comes on.
// The screen's three are yours (session.json, done by src/shell/onbattery.h);
// Power saver and the waiting are the computer's (zirah-power-helper).
Card {
    id: card
    property var page                       // PowerPage: hue, host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: page.hue
    readonly property var idle: Power.idle
    readonly property bool dims: (idle.batteryDim || 0) === 1
    readonly property bool slows: (idle.batteryHz || 0) === 1
    readonly property bool plains: (idle.batteryPlain || 0) === 1
    readonly property bool ownEffects: Appearance.effects !== "Auto"
    // The classic looks have solid panels: there's no blur to see in them
    readonly property bool blurs: !c.square && (ownEffects ? Appearance.level === "Full" : Appearance.level !== "Basic")

    // The built-in screen: how fast plugged in, and whether it has a slower rate
    readonly property var panel: {
        for (const o of Displays.outputs) if (o.builtIn) return o
        return null
    }
    readonly property real fast: panel ? Math.max(panel.fasterPlugged || 0, panel.current.refresh || 0) : 0
    readonly property real slow: {
        if (!panel || fast <= 75) return 0
        let best = 0
        for (const m of panel.modes)
            if (m.width === panel.current.width && m.height === panel.current.height && m.refresh >= 47 && m.refresh <= 75
                && (best === 0 || Math.abs(m.refresh - 60) < Math.abs(best - 60))) best = m.refresh
        return best
    }
    // The brightness plugged in, and on battery (onbattery.h: four fifths, never under a quarter)
    readonly property int lit: Power.brightness < 0 ? -1 : page.onBattery && dims ? Math.min(100, Math.round(Power.brightness / 0.8)) : Power.brightness
    function dimmed(p) { return p <= 30 ? p : Math.max(25, Math.round(p * 0.8)) }
    function hz(r) { return qsTr("%1 Hz").arg(Math.round(r)) }

    readonly property url wallpaper: {
        const v = (Appearance.wallpapers || {})[Appearance.theme] || Theme.defaultWallpaper(Appearance.theme) || ""
        if (v === "" || v === "pattern") return ""
        return v.startsWith("/") ? "file://" + v : "file:///usr/share/zirah/wallpapers/" + v + ".webp"
    }

    padding: 16

    component Fact: Row {
        property string glyph
        property string words
        property bool changed: false        // another one than plugged in: in the page's colour
        spacing: 4
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; path: parent.glyph
                   color: parent.changed ? (card.c.mono ? card.c.text : card.hue.ink) : card.c.muted }
        Text { anchors.verticalCenter: parent.verticalCenter; text: parent.words; color: parent.changed ? (card.c.mono ? card.c.text : card.hue.ink) : card.c.muted
               font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: parent.changed ? Font.DemiBold : Font.Normal; font.features: { "tnum": 1 } }
    }

    // A laptop with your desktop on it, as bright, as fast and as frosted as it will be
    component Laptop: Item {
        id: lap
        property string label
        property real light: 1              // how bright: 1 as plugged in
        property real rate: 60
        property bool frosted: true
        property bool battery: false
        width: 220; height: 152
        Rectangle {
            id: lid
            x: 14; width: parent.width - 28; height: 122
            radius: card.c.square ? 0 : 9
            color: card.c.mono ? card.c.text : card.t.dark ? "#3F444E" : "#334155"
            Item {
                id: glass
                anchors.fill: parent; anchors.margins: 5
                clip: true
                Rectangle { anchors.fill: parent; color: card.c.mono ? card.c.bg : Theme.t.wall || card.hue.wash }
                Image { id: picture; anchors.fill: parent; source: card.wallpaper; fillMode: Image.PreserveAspectCrop; sourceSize.width: 400; asynchronous: true; visible: !card.c.mono }
                // A panel over it: frosted (the picture behind, blurred) or only see-through
                Item {
                    id: sheet
                    x: 14; y: 12; width: parent.width - 28; height: 46
                    clip: true
                    Image { visible: lap.frosted && !card.c.mono; x: -sheet.x - 6; y: -sheet.y - 6; width: glass.width + 12; height: glass.height + 12
                            source: card.wallpaper; fillMode: Image.PreserveAspectCrop; sourceSize.width: 9; smooth: true; asynchronous: true }
                    Rectangle {
                        anchors.fill: parent
                        color: card.c.mono ? (lap.frosted ? card.c.bg : "transparent") : Paint.alpha(card.t.dark ? "#1C1C20" : "#FFFFFF", lap.frosted ? 0.5 : 0.62)
                        border.width: 1; border.color: card.c.mono ? card.c.text : Paint.alpha(card.t.dark ? "#FFFFFF" : "#0F172A", 0.16)
                    }
                    Column {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        spacing: 5
                        Rectangle { width: sheet.width * 0.42; height: 4; radius: card.c.square ? 0 : 2; color: card.c.mono ? card.c.text : card.t.dark ? "#FFFFFF" : "#0F172A"; opacity: card.c.mono ? 1 : 0.75 }
                        Rectangle { width: sheet.width * 0.66; height: 3; radius: card.c.square ? 0 : 1.5; color: card.c.mono ? card.c.text : card.t.dark ? "#FFFFFF" : "#0F172A"; opacity: card.c.mono ? 1 : 0.4 }
                        Rectangle { width: sheet.width * 0.54; height: 3; radius: card.c.square ? 0 : 1.5; color: card.c.mono ? card.c.text : card.t.dark ? "#FFFFFF" : "#0F172A"; opacity: card.c.mono ? 1 : 0.4 }
                    }
                }
                // Something crossing the screen: more pictures a second, closer steps
                Repeater {
                    id: steps
                    model: Math.max(3, Math.min(13, Math.round(lap.rate / 12)))
                    delegate: Rectangle {
                        required property int index
                        width: 13; height: 13; radius: card.c.square ? 0 : 6.5
                        x: 14 + index * (glass.width - 28 - width) / Math.max(1, steps.count - 1)
                        y: glass.height - 34
                        color: card.c.mono ? (index === steps.count - 1 ? card.c.text : card.c.bg) : "#FFFFFF"
                        border.width: card.c.mono ? 1 : 0; border.color: card.c.text
                        opacity: card.c.mono ? 1 : 0.14 + 0.86 * (index + 1) / steps.count
                    }
                }
                // Darker
                Rectangle { anchors.fill: parent; color: "#000000"; opacity: card.c.mono ? 0 : (1 - lap.light) * 1.5
                            Behavior on opacity { NumberAnimation { duration: Theme.dur } } }
            }
        }
        Rectangle { y: lid.height; width: parent.width; height: 8; radius: card.c.square ? 0 : 4; color: card.c.mono ? card.c.text : card.t.dark ? "#6B7280" : "#94A3B8"
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 40; height: 3; radius: card.c.square ? 0 : 1.5; color: card.c.mono ? card.c.bg : Paint.alpha("#0F172A", 0.35) } }
        Row {
            y: lid.height + 13
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; color: card.c.text
                       path: lap.battery ? "M4 7h14a1 1 0 0 1 1 1v8a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V8a1 1 0 0 1 1-1z M22 10v4" : "M9 2v5 M15 2v5 M6 7h12v4a6 6 0 0 1-12 0z M12 17v5" }
            Text { anchors.verticalCenter: parent.verticalCenter; text: lap.label; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        }
    }

    Column {
        width: parent.width
        spacing: 2
        Text { text: qsTr("On battery"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
               Accessible.role: Accessible.Heading; Accessible.name: text }
        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("What changes by itself when you unplug. It all goes back when you plug in again.")
               color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5) }
    }

    // ---- The two pictures ----
    Item { width: 1; height: 12 }
    Item {
        // The facts under the two laptops: none on a computer whose screen Zirah
        // can't read in a look without blur, and then no empty band below them
        readonly property bool facts: card.lit > 0 || card.fast > 0 || card.blurs
        width: parent.width; height: facts ? 182 : 152
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Your screen plugged in, and as it will be on battery")
        readonly property real gap: Math.max(24, (width - atDesk.width - unplugged.width) / 3)
        Laptop { id: atDesk; x: parent.gap; label: qsTr("Plugged in"); rate: card.fast > 0 ? card.fast : 60; frosted: card.blurs }
        Laptop { id: unplugged; x: parent.width - width - parent.gap; label: qsTr("On battery"); battery: true
                 light: card.dims && card.lit !== 0 ? 0.8 : 1
                 rate: card.slows && card.slow > 0 ? card.slow : atDesk.rate
                 frosted: atDesk.frosted && (!card.plains || card.ownEffects) }
        // From one to the other
        Row {
            anchors.horizontalCenter: parent.horizontalCenter; y: 52
            spacing: 5
            Repeater {
                model: 3
                delegate: Rectangle { required property int index; width: 6; height: 6; radius: card.c.square ? 0 : 3; color: card.c.mono ? card.c.text : card.hue.mid; opacity: card.c.mono ? 1 : 0.35 + index * 0.3 }
            }
        }
        Repeater {
            model: [atDesk, unplugged]
            delegate: Row {
                id: facts
                required property var modelData
                required property int index
                readonly property bool second: index === 1
                x: modelData.x + (modelData.width - width) / 2; y: 164
                spacing: 10
                Fact { visible: card.lit > 0; changed: facts.second && card.dims && card.dimmed(card.lit) !== card.lit
                       glyph: "M12 7.5a4.5 4.5 0 1 0 0 9a4.5 4.5 0 1 0 0-9z M12 2v2 M12 20v2 M2 12h2 M20 12h2 M5 5l1.4 1.4 M17.6 17.6L19 19 M5 19l1.4-1.4 M17.6 6.4L19 5"
                       words: Math.round(facts.second && card.dims ? card.dimmed(card.lit) : card.lit) + "%" }
                Fact { visible: card.fast > 0; changed: facts.second && facts.modelData.rate < atDesk.rate - 1
                       glyph: "M3 12h3l3-7 4 14 3-7h5"; words: card.hz(facts.modelData.rate) }
                Fact { visible: card.blurs; changed: facts.second && atDesk.frosted && !facts.modelData.frosted
                       glyph: "M4 5h16v14H4z M4 10h16"; words: facts.modelData.frosted ? qsTr("Blur") : qsTr("No blur") }
            }
        }
    }

    // ---- The battery, from full to empty ----
    Item { width: 1; height: 10 }
    Item {
        id: cellRow
        visible: Power.modes.length > 0
        width: parent.width; height: 52
        readonly property int at: Power.modes.indexOf("power-saver") >= 0 && Power.modeBattery !== "power-saver" ? Power.saverAt : 0
        readonly property string usual: Power.modeBattery === "power-saver" ? qsTr("Power saver") : Power.modeBattery === "performance" ? qsTr("Performance") : qsTr("Balanced")
        Accessible.role: Accessible.Graphic
        Accessible.name: at > 0 ? qsTr("%1 until %2%, then Power saver").arg(usual).arg(at) : usual
        Rectangle {
            id: cell
            width: parent.width - 9; height: 30
            radius: card.c.square ? 0 : 8
            color: card.c.mono ? card.c.bg : card.c.card
            border.width: 2; border.color: card.c.mono ? card.c.text : card.hue.ink
            readonly property real inner: width - 8
            function xAt(p) { return 4 + inner * p / 100 }
            Rectangle {
                visible: cellRow.at > 0
                x: 4; y: 4; width: cell.inner * cellRow.at / 100 - 1; height: parent.height - 8; radius: card.c.square ? 0 : 4
                color: card.c.mono ? card.c.text : card.t.dark ? "#F59E0B" : "#FBBF24"
                PathIcon { anchors.centerIn: parent; visible: parent.width > 22; size: 15; lineWidth: 2; color: card.c.mono ? card.c.bg : "#3B2A05"; path: "M5 19C4 10 10 4 20 4c0 10-6 16-13 14 M5 19c2-5 5-8 9-10" }
            }
            Rectangle {
                id: rest
                x: cellRow.at > 0 ? cell.xAt(cellRow.at) + 1 : 4; y: 4; width: cell.width - 4 - x; height: parent.height - 8; radius: card.c.square ? 0 : 4
                color: card.c.mono ? card.c.bg : Paint.alpha(card.hue.mid, card.t.dark ? 0.5 : 0.35)
                // In the middle, or beside the mark of where it is now: on its wider side
                readonly property real mark: page.percent > 0 ? cell.xAt(page.percent) - x : -1
                readonly property bool crossed: Math.abs(mark - width / 2) < usualWords.width / 2 + 8
                Text { id: usualWords; anchors.verticalCenter: parent.verticalCenter; text: cellRow.usual
                       x: (!rest.crossed ? rest.width : rest.mark > rest.width / 2 ? rest.mark : rest.width + rest.mark) / 2 - width / 2; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
            }
            // Where it is now
            Rectangle {
                visible: page.percent > 0
                x: Math.max(3, Math.min(cell.width - 6, cell.xAt(page.percent) - 1.5)); y: -4; width: 3; height: parent.height + 8; radius: card.c.square ? 0 : 1.5
                color: card.c.text
                border.width: 1; border.color: card.c.card
            }
        }
        Rectangle { x: cell.width + 1; y: 9; width: 7; height: 12; radius: card.c.square ? 0 : 2.5; color: card.c.mono ? card.c.text : card.hue.ink }
        Text { id: nowWords; y: 36; x: Math.max(saverWords.visible ? saverWords.x + saverWords.width + 10 : 0, Math.min(cell.width - width, cell.xAt(page.percent) - width / 2)); text: qsTr("%1% now").arg(page.percent)
               color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.features: { "tnum": 1 } }
        Text { id: saverWords; visible: cellRow.at > 0; y: 36; text: qsTr("Power saver from %1%").arg(cellRow.at)
               color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11) }
    }
    Item { width: 1; height: 6 }

    // ---- The choices ----
    component Choice: Item {
        id: choice
        property string title
        property string sub
        property bool line: true
        default property alias control: slot.data
        width: parent ? parent.width : 0
        height: Math.max(words.implicitHeight, slot.childrenRect.height) + 18
        Rectangle { visible: choice.line; width: parent.width; height: 1; color: card.c.divider }
        Column {
            id: words
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - slot.childrenRect.width - 16
            spacing: 1
            Text { width: parent.width; wrapMode: Text.Wrap; text: choice.title; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
            Text { visible: choice.sub !== ""; width: parent.width; wrapMode: Text.Wrap; text: choice.sub; color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Item { id: slot; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; width: childrenRect.width; height: childrenRect.height }
    }
    Choice {
        visible: cellRow.visible && Power.modes.indexOf("power-saver") >= 0 && Power.modeBattery !== "power-saver"
        title: qsTr("Power saver comes on by itself")
        sub: qsTr("Until you plug in. Pick another mode at the top and that one stays.")
        Dropdown {
            width: 160; fontSize: 12
            enabled: !Power.busy
            menu: card.page.host ? card.page.host.menu : null
            options: [50, 30, 20, 10].map((p) => ({ value: p, label: qsTr("At %1%").arg(p) })).concat([{ value: 0, label: qsTr("Never") }])
            current: Power.saverAt
            onPicked: (v) => Power.setSaverAt(v)
        }
    }
    Choice {
        visible: Power.brightness >= 0
        title: qsTr("A darker screen")
        sub: qsTr("A fifth less light. Your own brightness comes back with the charger.")
        Toggle { name: qsTr("A darker screen"); checked: card.dims; onToggled: (on) => Power.setIdle("batteryDim", on ? 1 : 0) }
    }
    Choice {
        visible: card.slow > 0
        title: qsTr("%1 pictures a second instead of %2").arg(Math.round(card.slow)).arg(Math.round(card.fast))
        sub: qsTr("You see the difference in fast games, hardly anywhere else.")
        Toggle { name: qsTr("%1 pictures a second instead of %2").arg(Math.round(card.slow)).arg(Math.round(card.fast)); checked: card.slows; onToggled: (on) => Power.setIdle("batteryHz", on ? 1 : 0) }
    }
    Choice {
        visible: !card.c.square && (card.blurs || card.ownEffects)      // (no blur without a graphics card)
        title: qsTr("No blur behind panels and windows")
        sub: card.ownEffects ? qsTr("You chose the effects yourself in Appearance, so they stay as they are.") : qsTr("Windows show your wallpaper instead of what’s behind them, and the top bar and the dock are see-through without frost: less to draw.")
        Toggle { name: qsTr("No blur behind panels and windows"); checked: card.plains && !card.ownEffects; enabled: !card.ownEffects; onToggled: (on) => Power.setIdle("batteryPlain", on ? 1 : 0) }
    }
    Choice {
        title: qsTr("Backups and app updates wait")
        sub: qsTr("They start soon after you plug in. One that’s more than a day late goes ahead with half a battery.")
        Toggle { name: qsTr("Backups and app updates wait"); checked: Power.backgroundWaits; enabled: !Power.busy; onToggled: (on) => Power.setBackgroundWaits(on) }
    }
    // PCI Express links, PCI devices and the computer's own USB devices sleep
    // when idle, and a few more (zirah-power-helper, "deep"; 0.9.9)
    Choice {
        title: qsTr("Deeper saving")
        sub: qsTr("Wi-Fi, sound, the card reader and the camera sleep while you aren’t using them. Turn it off if one of them stutters.") + "\n"
             + qsTr("Mice, keyboards and docks you plug in are left alone.")
        Toggle { name: qsTr("Deeper saving"); checked: Power.deepSaving; enabled: !Power.busy; onToggled: (on) => Power.setDeepSaving(on) }
    }
}
