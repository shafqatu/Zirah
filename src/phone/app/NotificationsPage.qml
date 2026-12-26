import QtQuick
import Zirah.Ui
import Zirah.Phone
import "Glyphs.js" as G

// The phone's notifications (canvas board PhoneMessages, step
// "Notifications"): cleared here, cleared there; chat apps that let you
// answer get a reply field. Beside them, today by app, each with its switch.
Item {
    id: page
    readonly property var win: Window.window
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ph: Phone.phone
    readonly property bool iphone: ph.kind === "iphone"
    readonly property var notes: Phone.notes.filter(n => !n.held && !n.pending)
    readonly property var today: (ph.today && ph.today.apps) || ({})
    readonly property var apps: {
        const all = Object.keys(ph.apps || {}).map(a => ({ name: a, on: ph.apps[a] !== false, n: (today[a] || [0, 0])[0] + (today[a] || [0, 0])[1] }))
        all.sort((a, b) => b.n - a.n)
        return all
    }
    readonly property int most: Math.max(1, ...apps.map(a => a.n))

    Flickable {
        id: listFlick
        x: 0; width: parent.width - side.width; height: parent.height
        contentHeight: col.implicitHeight + 30
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 22; y: 20; width: parent.width - 44; spacing: 10
            Column {
                width: parent.width; spacing: 3
                Text { text: qsTr("Notifications on %1").arg(page.ph.name || ""); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                       Accessible.role: Accessible.Heading }
                Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                       text: page.iphone ? qsTr("%n now · cleared here, cleared there; iPhone apps can’t be answered from here", "", page.notes.length)
                                         : qsTr("%n now · cleared here, cleared there", "", page.notes.length) }
            }
            Repeater {
                model: page.notes
                Rectangle {
                    id: card
                    required property var modelData
                    readonly property var n: modelData
                    width: col.width; height: nc.implicitHeight + 24
                    radius: page.c.radius
                    color: n.hidden ? page.win.soft("warn", 0.1) : page.c.card
                    border.width: 1; border.color: n.hidden ? page.win.soft("warn", 0.45) : page.c.cardBorder
                    Rectangle {
                        id: ic
                        x: 12; y: 12; width: 30; height: 30; radius: page.c.square ? 0 : 8
                        color: page.win.mono ? "transparent" : Qt.lighter(page.win.hue(card.n.app || ""), 1.85)
                        border.width: page.win.mono ? 1 : 0; border.color: page.c.text
                        Image { anchors.fill: parent; anchors.margins: 3; source: card.n.icon ? "file://" + card.n.icon : ""; visible: status === Image.Ready; fillMode: Image.PreserveAspectFit }
                        PathIcon { visible: !card.n.icon; anchors.centerIn: parent; size: 16; lineWidth: 2; color: page.win.hue(card.n.app || "")
                                   path: card.n.hidden ? G.lock : card.n.category === "call" ? G.call : G.bell }
                    }
                    Column {
                        id: nc
                        x: 52; y: 12; width: parent.width - 52 - 40; spacing: 3
                        Text { text: (card.n.app || qsTr("An app")) + " · " + page.win.when(card.n.time); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: card.n.title || ""; visible: text !== ""
                               color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 4; elide: Text.ElideRight; textFormat: Text.PlainText
                               text: card.n.hidden ? qsTr("Hidden by Android: one-time codes stay on the phone") : (card.n.text || "")
                               color: card.n.hidden ? page.win.tone("warn") : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                               font.italic: !!card.n.hidden }
                        // Answer it, where the app lets you
                        Row {
                            visible: !!card.n.replyId
                            width: parent.width; spacing: 6; topPadding: 4
                            Field { id: rep; width: parent.width - sendRep.width - 6; placeholder: qsTr("Reply…")
                                    onAccepted: if (text.trim()) { Phone.reply(card.n.id, text.trim()); text = "" } }
                            FButton { id: sendRep; primary: true; text: qsTr("Send"); enabled: rep.text.trim() !== ""; onClicked: { Phone.reply(card.n.id, rep.text.trim()); rep.text = "" } }
                        }
                        Row {
                            spacing: 6; topPadding: 4
                            visible: (card.n.actions || []).length > 0 || !!card.n.positive || !!card.n.negative
                            Repeater {
                                model: card.n.actions || []
                                FButton { required property string modelData; text: modelData; onClicked: Phone.act(card.n.id, modelData) }
                            }
                            FButton { visible: !!card.n.positive && !!card.n.positiveLabel; text: card.n.positiveLabel || ""; onClicked: Phone.act(card.n.id, "positive") }
                            FButton { visible: !!card.n.negative && !!card.n.negativeLabel; text: card.n.negativeLabel || ""; onClicked: Phone.act(card.n.id, "negative") }
                        }
                    }
                    PathIcon {
                        id: clearNote
                        visible: card.n.clearable !== false
                        anchors.right: parent.right; anchors.rightMargin: 14; y: 14; size: 12; lineWidth: 2.4; path: G.x; color: page.c.muted
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Clear")
                        MouseArea { id: clearMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Phone.dismiss(card.n.id) }
                        HoverTip { target: clearNote; hovered: clearMouse.containsMouse; text: qsTr("Clear") }
                    }
                }
            }
            Text {
                visible: page.notes.length === 0
                width: parent.width; topPadding: 30; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                text: page.ph.shares && page.ph.shares.notifications === false ? qsTr("Notifications are off for this phone.")
                    : qsTr("Nothing on the phone now.")
            }
        }
    }

    // Today, by app
    Rectangle {
        id: side
        anchors.right: parent.right
        width: Math.min(260, parent.width * 0.3); height: parent.height
        color: "transparent"
        Rectangle { width: 1; height: parent.height; color: page.c.divider }
        Column {
            x: 16; y: 22; width: parent.width - 32; spacing: 10
            Text { text: qsTr("Today, by app"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                   font.capitalization: Font.AllUppercase; font.letterSpacing: 0.4 }
            Repeater {
                model: page.apps
                Column {
                    required property var modelData
                    width: parent.width; spacing: 4
                    Item {
                        width: parent.width; height: 22
                        Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 80; elide: Text.ElideRight; text: modelData.name
                               color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        Text { anchors.right: tg.left; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: modelData.n
                               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        Toggle { id: tg; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; checked: modelData.on; name: modelData.name
                                 onToggled: (v) => Phone.setApp(modelData.name, v) }
                    }
                    Rectangle {
                        width: parent.width; height: 4; radius: 2; color: Qt.alpha(page.c.text, 0.08)
                        Rectangle { width: parent.width * modelData.n / page.most; height: parent.height; radius: 2
                                    color: modelData.on ? page.win.fill("ok") : page.win.fill("warn") }
                    }
                }
            }
            Text { width: parent.width; wrapMode: Text.Wrap; topPadding: 8; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                   text: qsTr("A switch off stops that app’s notifications reaching this computer; the phone keeps them. Counted here only, never sent anywhere.") }
        }
    }
}
