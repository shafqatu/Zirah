import QtQuick
import Zirah.Ui
import Zirah.Phone
import "Glyphs.js" as G

// Linking an iPhone (canvas board PhoneAnswer, steps "iPhone: pair" and
// "iPhone: switches"): Bluetooth pairing in the desktop's own Bluetooth card,
// then the three switches on the iPhone, each one part.
Flickable {
    id: page
    readonly property var win: Window.window
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var st: Phone.status
    readonly property var ph: Phone.phone
    readonly property var iphones: (st.iphones || []).filter(d => !d.linked)
    // This computer's Bluetooth as BlueZ has it now: {} until it answered, then
    // present, on, visible (others can find it) and notes (false: it can't have
    // Secure Connections; BlueZ never says that an adapter has them)
    readonly property var bt: st.bluetooth || ({})
    readonly property bool shown: bt.visible === true
    readonly property string able: bt.present === undefined ? "" : !bt.present ? "none" : !bt.on ? "off" : bt.notes ? "yes" : "texts"
    readonly property int secsLeft: Math.max(0, Math.round(((st.visibleUntil || 0) - page.win.now) / 1000))
    contentHeight: col.implicitHeight + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    component Switch3: Rectangle {
        property string title: ""
        property string sw: ""
        property string what: ""
        property string mode: "on"    // on | off
        property string stateText: ""
        width: parent ? parent.width : 0; height: 58
        radius: page.c.radius
        color: mode === "off" ? page.win.soft("warn", 0.1) : page.c.card
        border.width: 1; border.color: mode === "off" ? page.win.soft("warn", 0.45) : page.c.cardBorder
        Column {
            x: 14; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 200; spacing: 2
            Text { text: title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideRight; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                   text: qsTr("Switch: %1 · %2").arg(sw).arg(what) }
        }
        Rectangle {
            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
            width: stt.implicitWidth + 30; height: 22; radius: page.c.square ? 0 : 11
            color: page.win.soft(mode === "on" ? "ok" : "warn", 0.16)
            PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 2.6; path: mode === "on" ? G.check : G.warn; color: page.win.tone(mode === "on" ? "ok" : "warn") }
            Text { id: stt; x: 22; anchors.verticalCenter: parent.verticalCenter; text: stateText; color: page.win.tone(mode === "on" ? "ok" : "warn")
                   font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
        }
    }

    Column {
        id: col
        x: 26; y: 22; width: page.width - 52
        spacing: 16
        Column {
            width: parent.width; spacing: 4
            Text { text: Phone.step === "iphone-pair" ? qsTr("Link an iPhone") : Phone.step === "iphone-done" ? qsTr("%1 is linked").arg(page.ph.name) : qsTr("Three switches on the iPhone")
                   color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                   text: Phone.step === "iphone-pair" ? qsTr("Over Bluetooth, with nothing to install on the iPhone. Keep it within about ten metres of this computer.")
                       : qsTr("The iPhone decides what this computer may see. Each switch below opens one part; Zirah shows which are on.") }
        }

        // ---- Pair
        Row {
            visible: Phone.step === "iphone-pair"
            width: parent.width; spacing: 24
            Column {
                width: parent.width - pairMock.width - 24; spacing: 14
                Rectangle {
                    width: Math.min(parent.width, 360); height: 74; radius: page.c.radius
                    color: page.win.soft("accent", 0.1); border.width: 1; border.color: page.win.soft("accent", 0.35)
                    Rectangle { x: 14; anchors.verticalCenter: parent.verticalCenter; width: 44; height: 44; radius: 22; color: "transparent"; border.width: 3; border.color: page.win.fill("accent")
                                PathIcon { anchors.centerIn: parent; size: 22; lineWidth: 2.2; path: G.bluetooth; color: page.win.tone("accent") } }
                    Column {
                        x: 72; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 12 - (again.visible ? again.width + 8 : 0)
                        Text { text: page.shown ? qsTr("Visible as") : qsTr("Not visible now"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        Text { width: parent.width; elide: Text.ElideRight
                               text: page.st.btName || page.st.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        Text { visible: text !== ""
                               text: page.shown && page.secsLeft > 0 ? qsTr("for %1 more").arg(Math.floor(page.secsLeft / 60) + ":" + String(page.secsLeft % 60).padStart(2, "0")) : ""
                               color: page.win.tone("accent"); font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                    FButton { id: again; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                              visible: !page.shown && page.able !== "none" && page.able !== ""
                              text: page.able === "off" ? qsTr("Turn on Bluetooth") : qsTr("Show it again"); onClicked: Phone.visible() }
                }
                Repeater {
                    model: [qsTr("On the iPhone, open Settings › Bluetooth."), qsTr("Tap “%1” under Other Devices.").arg(page.st.btName || page.st.name || ""),
                            qsTr("Check the number matches on both (the desktop’s Bluetooth card shows it), then Pair.")]
                    Row {
                        required property string modelData
                        required property int index
                        spacing: 10; width: Math.min(col.width, 420)
                        Rectangle { width: 22; height: 22; radius: 11; color: page.win.mono ? "#000000" : page.c.accent
                                    Text { anchors.centerIn: parent; text: index + 1; color: "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold } }
                        Text { width: parent.width - 32; wrapMode: Text.Wrap; text: modelData; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
                // Paired iPhones not linked yet: one click links it
                Column {
                    width: Math.min(parent.width, 420); spacing: 8
                    visible: page.iphones.length > 0
                    Text { text: qsTr("Paired over Bluetooth"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.capitalization: Font.AllUppercase }
                    Repeater {
                        model: page.iphones
                        Rectangle {
                            required property var modelData
                            width: parent.width; height: 46; radius: page.c.radius; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                            PathIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; path: G.phone; color: page.c.text }
                            Column { x: 40; anchors.verticalCenter: parent.verticalCenter
                                Text { text: modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { text: modelData.paired ? (modelData.connected ? qsTr("Paired · connected") : qsTr("Paired")) : qsTr("Not paired yet"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) } }
                            FButton { anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; primary: true
                                      enabled: modelData.paired; text: qsTr("Link this iPhone"); onClicked: Phone.addIphone(modelData.address) }
                        }
                    }
                }
                // What this computer's Bluetooth can do for an iPhone
                Rectangle {
                    id: ableBox
                    readonly property string hue: page.able === "yes" ? "ok" : page.able === "none" ? "bad" : "warn"
                    visible: page.able !== ""
                    width: Math.min(parent.width, 420); height: an.implicitHeight + 18; radius: page.c.square ? 0 : 9
                    color: page.win.soft(hue, 0.12); border.width: 1; border.color: page.win.soft(hue, 0.4)
                    Column {
                        id: an
                        x: 12; y: 9; width: parent.width - 24; spacing: 2
                        Text { width: parent.width; wrapMode: Text.Wrap; color: page.win.tone(ableBox.hue); font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                               text: page.able === "yes" ? qsTr("This computer’s Bluetooth can link an iPhone.")
                                   : page.able === "texts" ? qsTr("Only texts will work with this computer’s Bluetooth.")
                                   : page.able === "off" ? qsTr("Bluetooth is off.")
                                   : qsTr("No Bluetooth found on this computer.") }
                        Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                               text: page.able === "yes" ? qsTr("Notifications also need Secure Connections. Zirah can’t tell if this adapter has it; many cheap USB dongles don’t, and then only texts work.")
                                   : page.able === "texts" ? qsTr("Notifications need a newer adapter, one with Secure Connections.")
                                   : page.able === "off" ? qsTr("Turn it on to link an iPhone. If it stays off, look for a wireless switch or key on this computer.")
                                   : qsTr("An iPhone links over Bluetooth. Plug in a USB Bluetooth adapter to link one.") }
                    }
                }
            }
            PhoneMock {
                id: pairMock
                caption: qsTr("On the iPhone: Settings › Bluetooth")
                Column {
                    width: parent.width; spacing: 6
                    Text { text: "Bluetooth"; color: "#0F172A"; font.pixelSize: 12; font.weight: Font.Bold }
                    Rectangle { width: parent.width; height: 22; radius: 5; color: "#F1F5F9"
                        Text { x: 6; anchors.verticalCenter: parent.verticalCenter; text: "Bluetooth"; color: "#0F172A"; font.pixelSize: 8 }
                        Rectangle { anchors.right: parent.right; anchors.rightMargin: 5; anchors.verticalCenter: parent.verticalCenter; width: 22; height: 13; radius: 7; color: "#16A34A" } }
                    Text { text: "OTHER DEVICES"; color: "#64748B"; font.pixelSize: 7 }
                    Rectangle { width: parent.width; height: 26; radius: 5; color: "#F1F5F9"
                        Text { x: 6; anchors.verticalCenter: parent.verticalCenter; text: page.st.btName || page.st.name || ""; color: "#0F172A"; font.pixelSize: 8; font.weight: Font.DemiBold } }
                }
            }
        }

        // ---- Switches
        Row {
            visible: Phone.step === "iphone-switches" || Phone.step === "iphone-done"
            width: parent.width; spacing: 24
            Column {
                width: parent.width - swMock.width - 24; spacing: 10
                readonly property var ip: page.ph.iphone || ({})
                Switch3 { title: qsTr("Texts and iMessages"); sw: "Show Notifications"; what: qsTr("new ones arrive here, and you can reply")
                          mode: parent.ip.map ? "on" : "off"; stateText: parent.ip.map ? qsTr("On · connected") : qsTr("Off: turn it on") }
                Switch3 { title: qsTr("Other apps’ notifications"); sw: "Share System Notifications"; what: qsTr("see and clear them here")
                          mode: parent.ip.ancs ? "on" : "off"; stateText: parent.ip.ancs ? qsTr("On") : qsTr("Off: turn it on") }
                Switch3 { title: qsTr("Names of who wrote"); sw: "Sync Contacts"; what: qsTr("names for numbers, kept with the messages")
                          mode: (page.st.kept && page.st.kept.names > 0) ? "on" : "off"
                          stateText: (page.st.kept && page.st.kept.names > 0) ? qsTr("On · %n names", "", page.st.kept.names) : qsTr("Off: turn it on") }
                Row {
                    width: parent.width; spacing: 10
                    Rectangle {
                        width: (parent.width - 10) / 2; height: n1.implicitHeight + 20; radius: page.c.radius; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                        Column { id: n1; x: 12; y: 10; width: parent.width - 24; spacing: 3
                            Text { text: qsTr("Sound stays on the iPhone"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                                   text: qsTr("Zirah doesn’t become the iPhone’s speaker or headset by pairing. Calls through the computer come later.") } }
                    }
                    Rectangle {
                        width: (parent.width - 10) / 2; height: n2.implicitHeight + 20; radius: page.c.radius; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                        Column { id: n2; x: 12; y: 10; width: parent.width - 24; spacing: 3
                            Text { text: qsTr("If a switch is missing"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                                   text: qsTr("Some iOS versions hide one until the computer asks. Zirah asks again when you come back to this page.") } }
                    }
                }
                FButton { primary: true; text: qsTr("Done"); onClicked: { Phone.step = ""; Phone.page = "messages" } }
            }
            PhoneMock {
                id: swMock
                caption: qsTr("Settings › Bluetooth › %1 ⓘ").arg(page.st.btName || page.st.name || "")
                Column {
                    width: parent.width; spacing: 7
                    Text { text: page.st.btName || page.st.name || ""; color: "#0F172A"; font.pixelSize: 11; font.weight: Font.Bold }
                    Text { text: "Connected"; color: "#64748B"; font.pixelSize: 7 }
                    Repeater {
                        model: [["Show Notifications", !!(page.ph.iphone || {}).map], ["Share System Notifications", !!(page.ph.iphone || {}).ancs], ["Sync Contacts", (page.st.kept || {}).names > 0]]
                        Rectangle {
                            required property var modelData
                            width: parent.width; height: 24; radius: 5; color: "#F1F5F9"
                            Text { x: 6; width: parent.width - 40; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap; text: modelData[0]; color: "#0F172A"; font.pixelSize: 7 }
                            Rectangle { anchors.right: parent.right; anchors.rightMargin: 5; anchors.verticalCenter: parent.verticalCenter; width: 22; height: 13; radius: 7
                                        color: modelData[1] ? "#16A34A" : "#CBD5E1" }
                        }
                    }
                }
            }
        }
    }
}
