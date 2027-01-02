import QtQuick
import Zirah.Ui
import Zirah.Phone
import "Glyphs.js" as G

// "Can I see my phone's messages?" (canvas board PhoneAnswer, step "The
// answer"): the window's own first screen while no phone is linked, so nobody
// links an iPhone expecting their old chats.
Flickable {
    id: page
    readonly property var win: Window.window
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    contentHeight: col.implicitHeight + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds

    component Bullet: Row {
        property string kind: "yes"      // yes | no | part
        property alias text: bt.text
        width: parent ? parent.width : 0; spacing: 8
        Rectangle {
            width: 16; height: 16; radius: 8; y: 1
            color: page.win.soft(kind === "yes" ? "ok" : kind === "no" ? "bad" : "warn", 0.18)
            border.width: page.win.mono ? 1 : 0; border.color: page.c.text
            PathIcon { anchors.centerIn: parent; size: 10; lineWidth: 2.6; color: page.win.tone(kind === "yes" ? "ok" : kind === "no" ? "bad" : "warn")
                       path: kind === "yes" ? G.check : kind === "no" ? G.x : "M6 12h12" }
        }
        Text { id: bt; width: parent.width - 24; wrapMode: Text.Wrap; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
    }
    component Mini: Column {
        // A phone's message list, drawn small
        property var people: []
        property color dot: "#16A34A"
        width: parent ? parent.width : 0; spacing: 6
        Text { text: qsTr("Messages"); color: "#0F172A"; font.family: page.t.font; font.pixelSize: 11; font.weight: Font.Bold }
        Repeater {
            model: parent.people
            Row {
                required property var modelData
                spacing: 6; opacity: modelData[2] ? 0.45 : 1
                Rectangle { width: 18; height: 18; radius: 9; color: page.win.hue(modelData[0])
                            Text { anchors.centerIn: parent; text: page.win.initials(modelData[0]); color: "#FFFFFF"; font.pixelSize: 7; font.weight: Font.Bold } }
                Column {
                    Text { text: modelData[0]; color: "#0F172A"; font.family: page.t.font; font.pixelSize: 8; font.weight: Font.DemiBold }
                    Text { text: modelData[1]; color: "#64748B"; font.family: page.t.font; font.pixelSize: 7 }
                }
            }
        }
    }
    component Timeline: Column {
        property int before: 0     // grey dots (before linking)
        property int after: 16
        property color hue: "#16A34A"
        property string leftText: ""
        property string rightText: ""
        property string midText: ""
        width: parent ? parent.width : 0; spacing: 4
        Row {
            spacing: (width - (before + after) * 8) / Math.max(1, before + after - 1)
            width: parent.width
            Repeater { model: parent.parent.before
                Rectangle { width: 8; height: 8; radius: 4; color: "transparent"; border.width: 1.5; border.color: Qt.alpha(page.c.muted, 0.6) } }
            Repeater { model: parent.parent.after
                Rectangle { width: 8; height: 8; radius: 4; color: page.win.mono ? page.c.text : hue } }
        }
        Item {
            width: parent.width; height: lt.implicitHeight
            Text { id: lt; text: leftText; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
            Text { anchors.horizontalCenter: parent.horizontalCenter; text: midText; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
            Text { anchors.right: parent.right; text: rightText; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
        }
    }
    component Side: Rectangle {
        id: side
        property string hueName: "ok"
        property string title: ""
        property string verdict: ""
        property string lead: ""
        property string how: ""
        property string glyph: ""
        property var people: []
        default property alias bullets: bl.data
        property alias timeline: tlSlot.data
        property string button: ""
        property bool primary: true
        signal go()
        width: (col.width - 18) / 2
        height: sideCol.implicitHeight + 32
        radius: page.c.square ? 0 : 14
        color: page.win.soft(hueName, page.win.dark ? 0.12 : 0.08)
        border.width: 1; border.color: page.win.soft(hueName, 0.35)
        Column {
            id: sideCol
            x: 16; y: 16; width: parent.width - 32; spacing: 12
            Row {
                spacing: 14
                width: parent.width
                // (the drawn phone steps aside where the words beside it would have a word
                // longer than their line, Finnish's "vastausmahdollisuudella": never broken in two)
                FontMetrics { id: leadMetrics; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                readonly property real longestWord: Math.max(1, ...String(side.lead).split(/\s+/).map(w => leadMetrics.advanceWidth(w)))
                PhoneMock {
                    id: mock
                    visible: parent.width - 112 - 14 >= parent.longestWord + 2
                    width: 112; height: 214
                    screen: "#FFFFFF"; ink: "#0F172A"
                    Mini { people: side.people }
                }
                Column {
                    width: parent.width - (mock.visible ? mock.width + 14 : 0); spacing: 8
                    Row {
                        spacing: 6
                        width: parent.width
                        PathIcon { size: 18; lineWidth: 2; path: side.glyph; color: page.c.text; anchors.verticalCenter: parent.verticalCenter }
                        Text { width: Math.min(implicitWidth, parent.width - 24); elide: Text.ElideRight; fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.round(Theme.fs(12))
                               text: side.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                    }
                    // The verdict, on two lines when the card is narrow
                    TextMetrics { id: verdictWords; text: vt.text; font: vt.font }
                    Rectangle {
                        width: vt.width + 22; height: Math.max(30, vt.implicitHeight + 10); radius: page.c.square ? 0 : 8
                        color: page.win.mono ? "#000000" : page.win.fill(side.hueName)
                        Text { id: vt; anchors.centerIn: parent; text: side.verdict; color: page.win.mono || side.hueName !== "warn" ? "#FFFFFF" : "#1F1300"
                               width: Math.max(0, Math.min(Math.ceil(verdictWords.advanceWidth) + 1, parent.parent.width - 22))
                               wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                               font.family: page.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: side.lead; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    Row {
                        spacing: 6; width: parent.width
                        PathIcon { size: 13; lineWidth: 2; path: side.hueName === "ok" ? G.wifi : G.bluetooth; color: page.c.muted }
                        Text { width: parent.width - 20; wrapMode: Text.Wrap; text: side.how; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
            Column { id: bl; width: parent.width; spacing: 7 }
            Text { text: qsTr("What reaches this computer"); color: page.win.tone(side.hueName); font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                   font.weight: Font.DemiBold; font.capitalization: Font.AllUppercase; font.letterSpacing: 0.4 }
            Item { id: tlSlot; width: parent.width; height: childrenRect.height }
            FButton { text: side.button; primary: side.primary; width: parent.width; onClicked: side.go() }
        }
    }

    Column {
        id: col
        x: 26; y: 22; width: page.width - 52
        spacing: 16
        Column {
            width: parent.width; spacing: 4
            Text { text: qsTr("Can I see my phone’s messages?"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold
                   Accessible.role: Accessible.Heading }
            Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                   text: qsTr("Yes, with both kinds of phone. An iPhone gives a lot less, because Apple lets a computer see only what arrives while it’s linked.") }
        }
        Row {
            width: parent.width; spacing: 18
            Side {
                hueName: "ok"; glyph: G.robot
                title: qsTr("Android phone"); verdict: qsTr("Yes")
                lead: qsTr("All your texts, old and new: read them, reply, start new ones. Other apps’ notifications too, with reply where the app has one.")
                how: qsTr("Over your Wi-Fi, with the free KDE Connect app")
                people: [["Sam Lee", "See you at 6?"], ["Priya Shah", "Photo"], ["Mum", "Call me later x"], ["Northwind", "Your parcel…"], ["Jordan Kim", "Thanks!"]]
                button: qsTr("Link an Android phone")
                onGo: { Phone.page = "link"; Phone.step = "android-app" }
                Bullet { kind: "yes"; text: qsTr("Texts and picture messages (SMS, MMS), the whole history the phone keeps") }
                Bullet { kind: "yes"; text: qsTr("Group texts, pictures open with a click") }
                Bullet { kind: "part"; text: qsTr("RCS chats (Google Messages’ chat features): only as notifications you can answer") }
                Bullet { kind: "yes"; text: qsTr("Notifications from every app; answer chat apps from here") }
                Bullet { kind: "part"; text: qsTr("Android hides one-time sign-in codes from other apps") }
                timeline: Timeline { after: 18; hue: page.win.fill("ok"); leftText: qsTr("Two years ago"); rightText: qsTr("Now") }
            }
            Side {
                hueName: "warn"; glyph: G.apple
                title: qsTr("iPhone"); verdict: qsTr("Yes, from now on")
                lead: qsTr("Texts and iMessages that arrive while it’s linked and nearby: read them, reply, write to one person. Nothing from before.")
                how: qsTr("Over Bluetooth, nothing to install on the iPhone")
                people: [["Sam Lee", "See you at 6?"], ["Priya Shah", "On my way"], ["Book club", "Read more…", true], ["Mum", "Call me later", true]]
                button: qsTr("Link an iPhone"); primary: false
                onGo: { Phone.page = "link"; Phone.step = "iphone-pair" }
                Bullet { kind: "yes"; text: qsTr("New texts and iMessages while the iPhone is in Bluetooth reach") }
                Bullet { kind: "no"; text: qsTr("Messages from before you linked, or while it was away") }
                Bullet { kind: "no"; text: qsTr("Group chats, photos, voice notes; reactions come as a line of text") }
                Bullet { kind: "part"; text: qsTr("Notifications from every app: see and clear them, no reply") }
                Bullet { kind: "no"; text: qsTr("Ringing a lost iPhone, or a shared clipboard") }
                timeline: Timeline { before: 10; after: 8; hue: page.win.fill("warn"); leftText: qsTr("Before linking: stays on the iPhone"); rightText: qsTr("Linked → now") }
            }
        }
    }
}
