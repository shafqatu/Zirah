import QtQuick
import Zirah.Ui
import Zirah.Phone
import "Glyphs.js" as G

// Linking an Android phone (canvas board PhoneAnswer, steps "Android: the
// app", "the key", "allow"): KDE Connect on the phone, the key both screens
// show, then what it may share.
Flickable {
    id: page
    readonly property var win: Window.window
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var st: Phone.status
    readonly property var pending: (st.pending || [])[0]
    readonly property var heard: st.heard || []
    contentHeight: col.implicitHeight + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    // A network's name starts the sentence ("wired network" → "Wired network")
    function cap(s) { return s ? String(s).charAt(0).toUpperCase() + String(s).slice(1) : "" }
    // A request to pair (from the phone, or our own): the key step
    onPendingChanged: if (pending && Phone.step === "android-app") Phone.step = "android-key"
    property string address: ""

    component StepCard: Rectangle {
        property string n: "1"
        property string title: ""
        property string body: ""
        default property alias extra: ex.data
        width: parent ? parent.width : 0; height: sc.implicitHeight + 24
        radius: page.c.radius; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
        Rectangle { x: 12; y: 12; width: 22; height: 22; radius: 11; color: page.win.mono ? "#000000" : page.c.accent
                    Text { anchors.centerIn: parent; text: n; color: "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold } }
        Column {
            id: sc
            x: 44; y: 12; width: parent.width - 56; spacing: 4
            Text { width: parent.width; wrapMode: Text.Wrap; text: title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: body; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            Item { id: ex; width: parent.width; height: childrenRect.height }
        }
    }
    component Note: Row {
        property string glyph: G.info
        property alias text: nt.text
        width: parent ? parent.width : 0; spacing: 8
        PathIcon { size: 14; lineWidth: 2; path: glyph; color: page.win.tone("accent"); y: 1 }
        Text { id: nt; width: parent.width - 22; wrapMode: Text.Wrap; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
    }

    Column {
        id: col
        x: 26; y: 22; width: page.width - 52
        spacing: 16
        Column {
            width: parent.width; spacing: 4
            Text {
                text: Phone.step === "android-key" ? qsTr("Check the key on both screens")
                    : Phone.step === "android-allow" ? qsTr("%1 is linked").arg(Phone.phone.name || qsTr("The phone"))
                    : qsTr("Link an Android phone")
                color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                text: Phone.step === "android-key" ? qsTr("The same eight characters must show on the phone and here. Then only these two can talk: each keeps the other’s key.")
                    : Phone.step === "android-allow" ? qsTr("Pick what it shares. Some parts also need a yes on the phone; Zirah waits and says so.")
                    : qsTr("Over your Wi-Fi, with the KDE Connect app. The phone and this computer talk directly, encrypted.")
            }
        }

        // ---- Step 1: the app, and phones heard
        Row {
            visible: Phone.step === "android-app" || Phone.step === ""
            width: parent.width; spacing: 16
            Column {
                width: 250; spacing: 10
                StepCard {
                    n: "1"; title: qsTr("Get KDE Connect"); body: qsTr("Free, from F-Droid or Google Play. The code holds only the download page’s address.")
                    Rectangle {
                        width: 108; height: 108; color: "#FFFFFF"; border.width: 1; border.color: page.c.cardBorder
                        QrCode { anchors.fill: parent; anchors.margins: 4; text: "https://kdeconnect.kde.org/download.html"; dark: "#000000"; light: "#FFFFFF" }
                    }
                }
                StepCard { n: "2"; title: qsTr("Open it on the same Wi-Fi"); body: qsTr("This computer shows up in its list as “%1”.").arg(page.st.name || "") }
                StepCard { n: "3"; title: qsTr("Tap it, then “Pair”"); body: qsTr("Or press Pair here when the phone shows up.") }
            }
            // The room: this computer in the middle, phones heard around it
            Rectangle {
                id: room
                width: parent.width - 250 - 16 - (mock.visible ? mock.width + 16 : 0); height: 430
                // The middle: lower in a narrow room, where the door card below is tall
                readonly property real cy: Math.max(60, Math.min(170, door.y - 118))
                radius: page.c.radius
                color: page.win.soft("teal", page.win.dark ? 0.12 : 0.08); border.width: 1; border.color: page.win.soft("teal", 0.3)
                Repeater {
                    model: 3
                    Rectangle {
                        required property int index
                        readonly property real r: 60 + index * 55
                        x: room.width / 2 - r; y: room.cy - r; width: r * 2; height: r * 2; radius: r
                        color: "transparent"; border.width: 1; border.color: Qt.alpha(page.win.teal, 0.25 - index * 0.06)
                    }
                }
                Column {
                    // (left out where the door card below reaches up to it: a very narrow room)
                    visible: y + height + 6 <= door.y
                    x: room.width / 2 - width / 2; y: room.cy - 26; spacing: 4
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 40; height: 40; radius: 20; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                                PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2; path: G.laptop; color: page.c.text } }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: page.st.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                }
                Repeater {
                    model: page.heard.slice(0, 4)
                    Rectangle {
                        required property var modelData
                        required property int index
                        x: room.width / 2 + [40, -200, 30, -190][index]; y: [30, 60, 250, 260][index]
                        width: 160; height: hc.implicitHeight + 16; radius: page.c.square ? 0 : 10
                        color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                        Column {
                            id: hc
                            x: 8; y: 8; width: parent.width - 16; spacing: 6
                            Text { text: modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Text { text: modelData.connected ? qsTr("KDE Connect · ready") : qsTr("KDE Connect · %1").arg(modelData.address); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                            FButton { primary: true; text: qsTr("Pair"); width: parent.width; enabled: !!modelData.connected; onClicked: Phone.pair(modelData.id) }
                        }
                    }
                }
                Text {
                    visible: page.heard.length === 0 && y + height + 8 <= door.y
                    x: room.width / 2 - width / 2; y: room.cy + 80; width: room.width - 40; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: qsTr("Looking for phones with KDE Connect open…"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                }
                // Where the door is open
                Rectangle {
                    id: door
                    x: 12; y: room.height - height - 12; width: room.width - 24; height: dc.implicitHeight + 16
                    radius: page.c.square ? 0 : 8
                    readonly property bool open: !!(page.st.network && page.st.network.open)
                    color: page.win.soft(open ? "ok" : "warn", 0.12); border.width: 1; border.color: page.win.soft(open ? "ok" : "warn", 0.4)
                    Column {
                        id: dc
                        x: 10; y: 8; width: parent.width - 20; spacing: 6
                        Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                               text: parent.parent.open ? qsTr("%1 is a network you trust, so the door is open while a phone is linked. On other networks it stays shut.").arg(page.cap(page.st.network.name) || qsTr("This network"))
                                                        : qsTr("%1 isn’t a network you trust, so phones can’t reach this computer here. Control Panel › Phones › Where it works can open it for an hour.").arg(page.cap(page.st.network && page.st.network.name) || qsTr("This network")) }
                        Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                               text: qsTr("Not showing up? Some routers block the search. Type the phone’s address (KDE Connect › Settings) here:") }
                        // (the button goes under the box in a narrow room)
                        Flow {
                            width: parent.width
                            spacing: 6
                            Field { id: addr; width: Math.min(150, parent.width); mono: true; placeholder: "192.168.1.24"; onAccepted: go.clicked() }
                            FButton { id: go; text: qsTr("Find it"); onClicked: Phone.addAddress(addr.text.trim()) }
                        }
                    }
                }
            }
            PhoneMock {
                id: mock
                // (the drawn phone steps aside when the room beside it would be too narrow
                // for its door card's words: a small window)
                visible: parent.width - 250 - 16 - width - 16 >= 260
                caption: qsTr("On the phone: KDE Connect")
                Column {
                    width: parent.width; spacing: 6
                    Text { text: "KDE Connect"; color: "#0F172A"; font.pixelSize: 12; font.weight: Font.Bold }
                    Text { text: "Available devices"; color: "#64748B"; font.pixelSize: 8 }
                    Rectangle { width: parent.width; height: 34; radius: 6; color: "#F1F5F9"
                        Column { x: 6; anchors.verticalCenter: parent.verticalCenter
                            Text { text: page.st.name || ""; color: "#0F172A"; font.pixelSize: 9; font.weight: Font.DemiBold }
                            Text { text: "Laptop · same Wi-Fi"; color: "#64748B"; font.pixelSize: 7 } } }
                    Rectangle { width: parent.width; height: 22; radius: 11; color: "#2563EB"
                        Text { anchors.centerIn: parent; text: "Request pairing"; color: "#FFFFFF"; font.pixelSize: 8; font.weight: Font.DemiBold } }
                    Text { text: "PAIRED DEVICES"; color: "#64748B"; font.pixelSize: 7 }
                    Text { text: "None yet"; color: "#94A3B8"; font.pixelSize: 8 }
                }
            }
        }

        // ---- Step 2: the key
        Row {
            visible: Phone.step === "android-key"
            width: parent.width; spacing: 30
            Column {
                width: parent.width - keyMock.width - 30; spacing: 16
                Rectangle {
                    width: Math.min(parent.width, 440); height: kc.implicitHeight + 32
                    radius: page.c.radius; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                    Column {
                        id: kc
                        x: 16; y: 16; width: parent.width - 32; spacing: 12
                        Row {
                            spacing: 10
                            AppIcon { appId: "org.zirah.Phone"; size: 34 }
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                Text { text: page.pending ? qsTr("Pair with %1?").arg(page.pending.name) : qsTr("Waiting for the phone…"); color: page.c.text
                                       font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                                Text { text: page.pending && page.pending.theyAsked ? qsTr("Asked from the phone a moment ago") : qsTr("Asked from here; accept it on the phone")
                                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                        Row {
                            spacing: 6
                            Repeater {
                                model: page.pending ? page.pending.key.split("") : ["·", "·", "·", "·", "·", "·", "·", "·"]
                                Rectangle {
                                    required property string modelData
                                    required property int index
                                    width: 36; height: 46; radius: page.c.square ? 0 : 6
                                    color: page.c.fieldBg; border.width: 1; border.color: page.c.fieldBorder
                                    Text { anchors.centerIn: parent; text: modelData; color: page.c.text; font.family: page.t.monoFont || "monospace"; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold }
                                    // a gap between the two halves
                                    Item { visible: index === 3; x: parent.width; width: 10; height: 1 }
                                }
                            }
                        }
                        Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                               text: qsTr("Made from both devices’ keys and the moment the phone asked. A device copying the name can’t copy this. If it’s different, don’t pair.") }
                        Row {
                            anchors.right: parent.right; spacing: 8
                            FButton { text: qsTr("Don’t pair"); enabled: !!page.pending; onClicked: { Phone.answerPair(page.pending.id, false); Phone.step = "android-app" } }
                            FButton { primary: true; text: qsTr("Pair"); enabled: !!page.pending && page.pending.theyAsked; onClicked: Phone.answerPair(page.pending.id, true) }
                        }
                    }
                }
                Column {
                    width: Math.min(parent.width, 440); spacing: 8
                    Note { glyph: G.key; text: qsTr("KDE Connect’s protocol, version 8: each side keeps the other’s certificate; a stranger with the same name shows up as new.") }
                    Note { glyph: G.refresh; text: qsTr("A request older than 30 minutes is thrown away.") }
                    Note { glyph: G.lock; text: qsTr("After pairing, everything goes over TLS between these two only.") }
                }
            }
            PhoneMock {
                id: keyMock
                Column {
                    width: parent.width; spacing: 8
                    Text { text: "KDE Connect"; color: "#0F172A"; font.pixelSize: 12; font.weight: Font.Bold }
                    Rectangle { width: parent.width; height: 46; radius: 6; color: "#F1F5F9"
                        Column { x: 6; anchors.verticalCenter: parent.verticalCenter
                            Text { text: "Pairing request"; color: "#0F172A"; font.pixelSize: 9; font.weight: Font.DemiBold }
                            Text { text: "“%1” wants to pair".arg(page.st.name || ""); color: "#64748B"; font.pixelSize: 7 } } }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: page.pending ? page.pending.key.substring(0, 4) + " " + page.pending.key.substring(4) : "···· ····"
                           color: "#0D9488"; font.family: page.t.monoFont || "monospace"; font.pixelSize: 15; font.weight: Font.Bold }
                    Rectangle { width: parent.width; height: 22; radius: 11; color: "#2563EB"
                        Text { anchors.centerIn: parent; text: "Accept"; color: "#FFFFFF"; font.pixelSize: 8; font.weight: Font.DemiBold } }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: "Reject"; color: "#2563EB"; font.pixelSize: 8 }
                }
            }
        }

        // ---- Step 3: what it shares
        Row {
            visible: Phone.step === "android-allow"
            width: parent.width; spacing: 24
            Column {
                width: parent.width - allowMock.width - 24; spacing: 10
                ShareGrid { width: parent.width }
                FButton { primary: true; text: qsTr("Done"); onClicked: { Phone.step = ""; Phone.page = "messages" } }
            }
            PhoneMock {
                id: allowMock
                caption: qsTr("Android asks once for texts. Zirah waits and says so.")
                Column {
                    width: parent.width; spacing: 8; y: 60
                    Text { text: "KDE Connect"; color: "#0F172A"; font.pixelSize: 12; font.weight: Font.Bold }
                    Rectangle { width: parent.width; height: 110; radius: 8; color: "#F1F5F9"
                        Column { x: 8; y: 10; width: parent.width - 16; spacing: 8
                            Text { width: parent.width; wrapMode: Text.Wrap; text: "Allow KDE Connect to send and view SMS messages?"; color: "#0F172A"; font.pixelSize: 9; font.weight: Font.DemiBold }
                            Rectangle { width: parent.width; height: 22; radius: 11; color: "#2563EB"
                                Text { anchors.centerIn: parent; text: "Allow"; color: "#FFFFFF"; font.pixelSize: 8; font.weight: Font.DemiBold } }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: "Don’t allow"; color: "#2563EB"; font.pixelSize: 8 } } }
                }
            }
        }
    }
}
