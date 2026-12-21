import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "Paint.js" as Paint
import "AccountsParts.js" as P

// Accounts › How it works (the board "Accounts", step "How it works"): one
// sealed service per person (zirah-pim) keeps every event and card; each
// program asks it only its own kind of question over its own socket (Mail,
// sealed, only "who matches what I typed" and invitations; the top bar only
// today), and the service reaches only the keyring, the person's own account
// servers and its own files.
Column {
    id: hw
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var deep: Paint.deep("#0EA5E9", t, c)
    readonly property var leftNodes: [
        { y: 0, title: qsTr("Calendar"), text: qsTr("Everything: read, change, sync now"), fx: "calendar", hue: "#E11D48", d: P.icon.calendar },
        { y: 82, title: qsTr("Contacts"), text: qsTr("Everything for contacts"), fx: "contacts", hue: "#B45309", d: P.icon.person },
        { y: 164, title: qsTr("Mail, sealed"), text: qsTr("Find people by what you typed; hand over an invitation"), fx: "mail", hue: "#0EA5E9", d: P.icon.mail, narrow: true },
        { y: 246, title: qsTr("The top bar"), text: qsTr("Today’s events and reminders, nothing more"), fx: "", hue: "#475569", d: P.icon.bell },
        { y: 328, title: qsTr("Nearby Share"), text: qsTr("A name and picture for a device key"), fx: "nearby", hue: "#0D9488", d: P.icon.nearby }]
    readonly property var rightNodes: [
        { y: 18, h: 80, title: qsTr("Keyring"), text: qsTr("Tokens and app passwords, by its own socket"), fx: "passwords", hue: "#6366F1", d: P.icon.key },
        { y: 150, h: 80, title: qsTr("Your account servers"), text: qsTr("HTTPS only; never anywhere you didn’t add"), fx: "", hue: "#16A34A", d: P.icon.globe },
        { y: 282, h: 92, title: qsTr("Its files"), text: qsTr("~/.local/share/zirah/pim: an index, and each event and card as the server sent it. In Backup."), fx: "", hue: "#D97706", d: P.icon.folder }]

    component Node: Rectangle {
        id: node
        property var info: ({})
        radius: hw.c.square ? 0 : 12
        color: hw.c.mono ? hw.c.bg : hw.t.dark ? Paint.alpha("#FFFFFF", 0.07) : "#FFFFFF"
        border.width: hw.c.mono ? 1.5 : 1
        border.color: hw.c.mono ? hw.c.text : hw.c.cardBorder
        Item {
            id: nodeIcon
            x: 10; anchors.verticalCenter: parent.verticalCenter
            width: 30; height: 30
            FxIcon { id: fx; anchors.fill: parent; size: 30; iconId: node.info.fx || "" }
            NetIconBox { visible: !fx.available; width: 30; hue: node.info.hue || "#64748B"; path: node.info.d || "" }
        }
        Column {
            anchors.left: nodeIcon.right; anchors.leftMargin: 9; anchors.right: parent.right; anchors.rightMargin: 9
            anchors.verticalCenter: parent.verticalCenter
            Text { width: parent.width; elide: Text.ElideRight; text: node.info.title || ""; color: hw.c.text; font.family: hw.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; text: node.info.text || ""; color: hw.c.muted; font.family: hw.t.font; font.pixelSize: Theme.fs(11) }
        }
    }
    component Tag: Rectangle {
        property string text
        width: tagText.implicitWidth + 12; height: 18
        radius: hw.c.square ? 0 : 9
        color: hw.c.mono ? hw.c.bg : hw.c.card
        border.width: 1; border.color: hw.c.mono ? hw.c.text : hw.c.cardBorder
        Text { id: tagText; anchors.centerIn: parent; text: parent.text; color: hw.c.muted; font.family: hw.t.font; font.pixelSize: Theme.fs(10) }
    }

    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("One service keeps every calendar and contact for Mail, Calendar, Contacts and the top bar")
        color: hw.c.text; font.family: hw.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }

    Item {
        id: board
        width: parent.width
        height: 400
        readonly property real s: width / 760
        function px(v) { return v * s }
        readonly property real cx: px(268)
        readonly property real cw: px(222)
        readonly property real cy: 150
        readonly property real ch: 92

        // The links
        Repeater {
            model: hw.leftNodes
            delegate: Shape {
                id: l
                required property var modelData
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: hw.c.mono ? hw.c.text : Paint.alpha(hw.c.text, hw.t.dark ? 0.4 : 0.3)
                    strokeWidth: 2; fillColor: "transparent"
                    strokeStyle: l.modelData.narrow ? ShapePath.DashLine : ShapePath.SolidLine
                    dashPattern: [2.5, 2.5]
                    startX: board.px(214); startY: l.modelData.y + 33
                    PathCubic { x: board.cx; y: board.cy + board.ch / 2; control1X: board.px(244); control1Y: l.modelData.y + 33; control2X: board.px(240); control2Y: board.cy + board.ch / 2 }
                }
            }
        }
        Repeater {
            model: hw.rightNodes
            delegate: Shape {
                id: r
                required property var modelData
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: hw.c.mono ? hw.c.text : Paint.alpha(hw.c.text, hw.t.dark ? 0.4 : 0.3)
                    strokeWidth: 2; fillColor: "transparent"
                    startX: board.cx + board.cw; startY: board.cy + board.ch / 2
                    PathCubic { x: board.px(546); y: r.modelData.y + 40; control1X: board.px(518); control1Y: board.cy + board.ch / 2; control2X: board.px(518); control2Y: r.modelData.y + 40 }
                }
            }
        }

        Repeater {
            model: hw.leftNodes
            delegate: Node { required property var modelData; info: modelData; x: 0; y: modelData.y; width: board.px(214); height: 66 }
        }
        Repeater {
            model: hw.rightNodes
            delegate: Node { required property var modelData; info: modelData; x: board.px(546); y: modelData.y; width: board.width - board.px(546); height: modelData.h }
        }

        // The service
        Rectangle {
            x: board.cx; y: board.cy
            width: board.cw; height: board.ch
            radius: hw.c.square ? 0 : 14
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: hw.deep.a }
                GradientStop { position: 1; color: hw.deep.b }
            }
            Item {
                id: coreIcon
                x: 12; anchors.verticalCenter: parent.verticalCenter
                width: 36; height: 36
                FxIcon { id: coreFx; anchors.fill: parent; size: 36; iconId: "accounts" }
                PathIcon { visible: !coreFx.available; anchors.centerIn: parent; size: 26; lineWidth: 2; color: hw.deep.text; path: P.icon.calendar }
            }
            Column {
                anchors.left: coreIcon.right; anchors.leftMargin: 10; anchors.right: parent.right; anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Calendar & Contacts service"); color: hw.deep.text; font.family: hw.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("zirah-pim, one per person: keeps, syncs, reminds. Sealed like Mail."); color: hw.deep.muted; font.family: hw.t.font; font.pixelSize: Theme.fs(10.5) }
            }
        }

        Tag { x: board.px(214); y: 168; text: qsTr("find · invitation") }
        Tag { x: board.px(214); y: 236; text: qsTr("today") }
        Tag { x: board.px(492); y: 132; text: qsTr("tokens") }
        Tag { x: board.px(492); y: 262; text: qsTr("own files") }
    }

    Row {
        width: parent.width
        spacing: 12
        Repeater {
            model: [
                { title: qsTr("One list of accounts"), text: qsTr("~/.config/zirah/accounts.json replaces Mail’s mail.json, moved over at first start. Secrets stay in the keyring.") },
                { title: qsTr("No session bus"), text: qsTr("Apps reach the service by its own socket, as Mail reaches the keyring; each app gets only its own kind of question.") },
                { title: qsTr("Standard formats"), text: qsTr("iCalendar and vCard 3 and 4; CalDAV, CardDAV and invitations by mail (iMIP); Microsoft Graph for Microsoft.") }]
            delegate: Card {
                required property var modelData
                width: Math.floor((parent.width - 24) / 3)
                padding: 12
                spacing: 4
                Text { text: modelData.title; color: hw.c.text; font.family: hw.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: hw.c.muted; font.family: hw.t.font; font.pixelSize: Theme.fs(11.5) }
            }
        }
    }
}
