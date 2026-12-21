import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Your earbuds › About: their name, model and version, how they're connected,
// finding them, forgetting them; and what only their maker's own devices do,
// so nobody looks for it here in vain.
Column {
    id: part
    property var page
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var pr: page ? page.pr : ({})
    readonly property var can: page ? page.can : ({})
    readonly property bool apple: page ? page.apple : false
    readonly property bool samsung: page ? page.samsung : false
    readonly property var art: EarbudArt.icons
    property bool beeping: false
    width: parent ? parent.width : 0
    Component.onDestruction: if (beeping) Earbuds.beep(pr.address, false)

    component Words: Text { color: part.c.text; font.family: part.t.font; font.pixelSize: Theme.fs(12.5); wrapMode: Text.Wrap }
    component Small: Text { color: part.c.muted; font.family: part.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }

    readonly property var facts: {
        const l = []
        if (pr.model) l.push([qsTr("Model"), pr.number && samsung ? qsTr("%1 (%2)").arg(pr.model).arg(pr.number) : pr.model])
        else l.push([qsTr("Kind"), pr.shape === "headset" ? qsTr("Bluetooth headphones") : qsTr("Bluetooth earbuds")])
        if (pr.firmware) l.push([qsTr("Version"), pr.firmware])
        l.push([qsTr("Connected"), !pr.connected ? qsTr("No") : page.codec === "" ? qsTr("Yes")
                : can.headsetMic || can.stereoMic ? (pr.mic === "failed" || pr.micFailed ? qsTr("%1 · microphone in headset mode").arg(page.codecName) : qsTr("%1 · microphone ready").arg(page.codecName)) : page.codecName])
        if (can.caseBattery && pr.box && pr.box.level >= 0) l.push([qsTr("Case"), pr.boxAt > 0 ? qsTr("%1% when you last opened it").arg(pr.box.level) : qsTr("%1%").arg(pr.box.level)])
        if (!pr.connected && page.lastHere !== "") l.push([qsTr("Last here"), page.lastHere])
        const s = Earbuds.serials[pr.address]
        if (s) {
            const names = can.headset ? [qsTr("Serial number")] : [qsTr("Serial number"), qsTr("Left one’s"), qsTr("Right one’s")]
            names.forEach((n, i) => { if (s[i]) l.push([n, s[i]]) })
        }
        return l
    }
    readonly property var away: apple ? [
        { d: art.update, title: qsTr("Updates for the AirPods"), sub: qsTr("They come by themselves near your iPhone, iPad or Mac.") },
        { d: art.pin, title: qsTr("Find My"), sub: qsTr("Use the Find My app. Zirah shows when they were last connected here.") },
        { d: art.ear, title: qsTr("Hearing test and hearing aid"), sub: qsTr("Set them up on an iPhone. Apple keeps the settings in the AirPods.") },
        { d: art.mic, title: qsTr("Siri"), sub: can.ask ? qsTr("Hold a stem for Ask Professor instead, if you use it.") : qsTr("It needs an Apple device.") }
    ] : samsung ? [
        { d: art.update, title: qsTr("Updates for the earbuds"), sub: qsTr("They come through Samsung’s Galaxy Wearable app on a phone.") },
        { d: art.pin, title: qsTr("SmartThings Find"), sub: qsTr("Use the app on your phone. Zirah shows when they were last connected here.") },
        { d: art.ear, title: qsTr("360 Audio and the ear tip test"), sub: qsTr("They need a Galaxy phone.") },
        { d: art.mic, title: qsTr("Bixby"), sub: qsTr("It needs a Galaxy phone.") }
    ] : [
        { d: art.touch, title: qsTr("Play, pause and changing the song"), sub: qsTr("Their buttons do it here too. What each press does is set by their maker.") },
        { d: art.sliders, title: qsTr("Noise control and the equalizer"), sub: qsTr("If they have them, use their own buttons, or their maker’s app on a phone.") },
        { d: art.update, title: qsTr("Updates"), sub: qsTr("They come through their maker’s app, if there is one.") }
    ]

    BudsGrid {
        id: halves
        width: parent.width
        across: 2; spacing: 12
        Rectangle {
            width: halves.cell; height: halves.tall
            implicitHeight: factCol.implicitHeight + 28
            radius: part.c.radius; color: part.c.card; border.width: 1; border.color: part.c.cardBorder
            Column {
                id: factCol
                x: 14; y: 12; width: parent.width - 28
                spacing: 5
                Small { text: qsTr("Name"); font.weight: Font.DemiBold; font.pixelSize: Theme.fs(12) }
                Row {
                    width: parent.width; spacing: 8
                    Field {
                        id: nameField
                        width: parent.width - renameButton.width - 8
                        name: qsTr("Name")
                        input.maximumLength: 60
                        text: part.pr.name || ""
                        onAccepted: renameButton.go()
                    }
                    PushButton {
                        id: renameButton
                        function go() { if (enabled) Earbuds.rename(part.pr.address, nameField.text.trim()) }
                        text: qsTr("Rename"); fontSize: 12.5; padding: 12
                        enabled: nameField.text.trim() !== "" && nameField.text.trim() !== part.pr.name
                        onClicked: go()
                    }
                }
                Item { width: 1; height: 1 }
                Column {
                    width: parent.width
                    Repeater {
                        model: part.facts
                        delegate: Item {
                            id: fact
                            required property var modelData
                            required property int index
                            width: parent.width; height: Math.max(33, factWhat.implicitHeight + 12)
                            Rectangle { visible: fact.index > 0; width: parent.width; height: 1; color: part.c.divider }
                            Small { width: 98; anchors.verticalCenter: parent.verticalCenter; text: fact.modelData[0]; font.pixelSize: Theme.fs(12.5) }
                            Words { id: factWhat; x: 102; width: parent.width - 102; anchors.verticalCenter: parent.verticalCenter; text: fact.modelData[1]; font.weight: Font.Medium; wrapMode: Text.WrapAnywhere }
                        }
                    }
                    Item {   // AirPods next to the computer, their case opened
                        visible: part.apple && !part.can.headset
                        width: parent.width; height: Math.max(36, selfWords.implicitHeight + 12)
                        Rectangle { width: parent.width; height: 1; color: part.c.divider }
                        Words { id: selfWords; width: parent.width - 50; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Connect by themselves when the case opens") }
                        Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: selfWords.text; checked: part.pr.bySelf === true; onToggled: (on) => part.page.set("bySelf", on) }
                    }
                    Item {   // Galaxy Buds: a Galaxy phone may take them without asking
                        visible: part.can.seamless === true
                        width: parent.width; height: Math.max(36, easyWords.implicitHeight + 12)
                        Rectangle { width: parent.width; height: 1; color: part.c.divider }
                        Words { id: easyWords; width: parent.width - 50; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Your Galaxy phone may take them over") }
                        Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: easyWords.text; enabled: part.page !== null && part.page.ready; checked: part.page !== null && part.page.now.seamless === 1; onToggled: (on) => part.page.set("seamless", on) }
                    }
                }
                Flow {
                    width: parent.width
                    topPadding: 8
                    spacing: 8
                    PushButton {
                        visible: part.pr.serials === true && Earbuds.serials[part.pr.address] === undefined
                        height: 28; fontSize: 12.5; padding: 12
                        text: qsTr("Show the serial number")
                        onClicked: Earbuds.askSerials(part.pr.address)
                    }
                    PushButton {
                        visible: part.can.find === true
                        height: 28; fontSize: 12.5; padding: 12
                        enabled: part.page !== null && part.page.ready
                        text: part.beeping ? qsTr("Stop the beeping") : qsTr("Make them beep")
                        onClicked: {
                            if (!part.beeping && part.pr.worn > 0) { part.page.host.toast(qsTr("Take them out of your ears first: it’s loud.")); return }
                            part.beeping = !part.beeping
                            Earbuds.beep(part.pr.address, part.beeping)
                        }
                    }
                    PushButton {
                        height: 28; fontSize: 12.5; padding: 12
                        text: part.apple ? qsTr("Forget these AirPods…") : qsTr("Forget them…")
                        onClicked: part.page.host.confirm.ask(qsTr("Forget “%1”?").arg(part.pr.name),
                                                              part.apple ? qsTr("They won’t connect here until you pair them again. Your iPhone keeps them.") : qsTr("They won’t connect here until you pair them again. Your phone keeps them."),
                                                              qsTr("Forget"), () => Earbuds.forget(part.pr.address))
                    }
                }
            }
        }
        Rectangle {
            width: halves.cell; height: halves.tall
            implicitHeight: awayCol.implicitHeight + 28
            radius: part.c.radius; color: part.c.card; border.width: 1; border.color: part.c.cardBorder
            Column {
                id: awayCol
                x: 14; y: 12; width: parent.width - 28
                spacing: 12
                Small { width: parent.width; text: part.apple ? qsTr("Only with an Apple device") : part.samsung ? qsTr("Only with a phone") : qsTr("What stays with their maker"); font.weight: Font.DemiBold; font.pixelSize: Theme.fs(12) }
                Repeater {
                    model: part.away
                    delegate: Item {
                        id: row
                        required property var modelData
                        width: awayCol.width; height: Math.max(28, rowCol.implicitHeight)
                        NetIconBox { width: 28; glyph: 16; path: row.modelData.d; hue: "#64748B" }
                        Column {
                            id: rowCol
                            x: 38; width: parent.width - 38
                            spacing: 1
                            Words { width: parent.width; text: row.modelData.title; font.weight: Font.DemiBold }
                            Small { width: parent.width; text: row.modelData.sub; lineHeight: 1.08 }
                        }
                    }
                }
            }
        }
    }
}
