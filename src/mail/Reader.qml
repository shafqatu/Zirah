import QtQuick
import Zirah.Ui
import Zirah.Mail
import "Icons.js" as Icons

// The open message: who and when, what Mail found out about its signature
// and encryption, the text (plain when there is plain; HTML made safe, with
// pictures from the internet held back), attachments, and what to do next.
Item {
    id: reader
    required property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var cur: Mail.current
    readonly property bool has: !!cur.key
    readonly property var sec: cur.security || ({})
    readonly property var prot: cur.protection || null
    property bool why: false
    onCurChanged: if (!prot) why = false

    // What the window's commands need from the open message's invitation (Message › Accept Invitation …)
    readonly property var invite: has && !!cur.invitation
        ? ({ canAnswer: inviteCard.answerOpen && (inviteCard.stranger || !inviteCard.inv.answering), stranger: inviteCard.stranger,
             myStatus: inviteCard.myStatus, canKeep: inviteCard.canKeep })
        : null
    // The commands of the open message that live here (Main.qml's run(id) sends them)
    function act(id) {
        switch (id) {
        case "tryAgain": Mail.open(reader.cur.key); return true
        case "openProtected": Mail.openProtected(); return true
        case "certificateDetails": reader.host.info.show(qsTr("Certificate"), reader.sec.details); return true
        case "saveCertificate": Mail.saveSignerCertificate(); reader.host.certRevision++; return true
        case "loadImages": Mail.loadImages(); return true
        case "plainText": Mail.showPlain(!reader.cur.plain); return true
        }
        if (id.startsWith("openAttachment:")) { Mail.openAttachment(Number(id.slice(15))); return true }
        if (id.startsWith("saveAttachment:")) { Mail.saveAttachment(Number(id.slice(15))); return true }
        return inviteCard.act(id)
    }

    // Links in the theme's accent
    // An invitation from someone you don't know: its links are only words (the stranger card says so)
    readonly property bool linksOff: !!cur.invitation && cur.invitation.known === false && !cur.invitation.loading
    readonly property string bodyHtml: {
        const css = reader.linksOff ? "<style>a { color: " + reader.c.muted + "; text-decoration: line-through; }</style>"
                                    : "<style>a { color: " + reader.c.accent + "; }</style>"
        const h = cur.html || ""
        return h.indexOf("</head>") >= 0 ? h.replace("</head>", css + "</head>") : css + h
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.bottomMargin: actions.visible ? actions.height : 0
        contentHeight: col.implicitHeight + 36
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        visible: reader.has

        Column {
            id: col
            x: 24; y: 18
            width: flick.width - 48
            spacing: 14

            // Who it's from, the subject and when
            Row {
                width: parent.width
                spacing: 14
                Avatar {
                    id: sender
                    visible: (reader.cur.fromName || "") !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    size: 46
                    name: reader.cur.fromName || ""
                    border.width: reader.c.mono ? 1 : 0
                    border.color: reader.t.cText
                    Accessible.ignored: true
                }
                Column {
                    width: parent.width - (sender.visible ? sender.width + parent.spacing : 0)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Text {
                        width: parent.width
                        text: reader.cur.subject || ""
                        wrapMode: Text.Wrap
                        color: reader.c.text
                        font.family: reader.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    Text {
                        width: parent.width
                        visible: text !== ""
                        text: reader.cur.meta || ""
                        wrapMode: Text.Wrap
                        color: reader.c.muted
                        font.family: reader.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
            }

            Text {
                visible: !!reader.cur.loading
                text: qsTr("Opening…")
                color: reader.c.muted
                font.family: reader.t.font; font.pixelSize: Theme.fs(13)
            }
            Banner {
                width: parent.width
                visible: !!reader.cur.error
                kind: "warn"
                icon: Icons.alert
                title: qsTr("Mail couldn't get this message")
                body: reader.cur.error || ""
                PushButton { text: qsTr("Try again"); implicitHeight: 26; fontSize: 12; padding: 10; readonly property string command: "tryAgain"; onClicked: reader.host.run(command) }
            }

            // Microsoft Purview message encryption
            Banner {
                width: parent.width
                visible: !!reader.prot
                kind: "warn"
                icon: Icons.lock
                title: qsTr("Protected with Microsoft’s message encryption")
                body: reader.prot ? reader.prot.body : ""
                PushButton {
                    visible: !!reader.prot && reader.prot.canOpen
                    primary: true
                    text: reader.prot ? reader.prot.button : ""
                    implicitHeight: 28; fontSize: 12; padding: 12
                    readonly property string command: "openProtected"
                    onClicked: reader.host.run(command)
                }
                PushButton {
                    text: qsTr("Why can’t Mail open it?")
                    implicitHeight: 28; fontSize: 12; padding: 12
                    onClicked: reader.why = !reader.why
                }
            }
            Text {
                width: Math.min(parent.width, 620)
                visible: !!reader.prot && reader.why
                text: qsTr("Microsoft’s protection uses its own locked format, not the open standard for encrypted mail that Mail reads. Opening it needs Microsoft’s servers and your Microsoft sign-in, so Mail sends you to Microsoft’s page instead of asking for your password.")
                wrapMode: Text.Wrap
                lineHeight: 1.2
                color: reader.c.text
                font.family: reader.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                width: Math.min(parent.width, 620)
                visible: !!reader.prot
                text: qsTr("Encrypted mail with certificates (S/MIME) works everywhere, Outlook included. When you write to this sender, Mail can encrypt that way if you have their certificate.")
                wrapMode: Text.Wrap
                lineHeight: 1.2
                color: reader.c.muted
                font.family: reader.t.font; font.pixelSize: Theme.fs(12)
            }

            // Signature and encryption
            Banner {
                width: parent.width
                visible: !!reader.sec.title
                kind: reader.sec.kind || "ok"
                icon: Icons[reader.sec.icon || "seal"] || ""
                title: reader.sec.title || ""
                body: reader.sec.body || ""
                PushButton {
                    visible: !!reader.sec.details
                    text: qsTr("Certificate details")
                    implicitHeight: 26; fontSize: 12; padding: 10
                    readonly property string command: "certificateDetails"
                    onClicked: reader.host.run(command)
                }
                PushButton {
                    visible: !!reader.sec.canSave || !!reader.sec.saved
                    enabled: !!reader.sec.canSave
                    text: reader.sec.saved ? qsTr("%1’s certificate is kept").arg(reader.sec.signerFirst)
                                           : qsTr("Save %1’s certificate").arg(reader.sec.signerFirst || "")
                    implicitHeight: 26; fontSize: 12; padding: 10
                    readonly property string command: "saveCertificate"
                    onClicked: reader.host.run(command)
                }
            }

            // An invitation, update, cancellation or answer (read by Calendar and Contacts' service)
            InviteCard {
                id: inviteCard
                width: Math.min(parent.width, 760)
                onCommand: (id) => reader.host.run(id)
                visible: !!reader.cur.invitation
                inv: reader.cur.invitation || ({})
            }

            // Pictures from the internet, held back
            Rectangle {
                width: parent.width
                visible: (reader.cur.blocked || 0) > 0 && !reader.cur.imagesLoaded
                height: imagesRow.implicitHeight + 16
                radius: reader.c.itemRadius
                color: reader.c.segBg
                border.width: reader.c.mono ? 1 : 0
                border.color: "#000000"
                Row {
                    id: imagesRow
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 24
                    spacing: 10
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; path: Icons.image; color: reader.c.text }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 25 - loadButton.width - 20
                        text: qsTr("Pictures from the internet are hidden, so the sender can't tell when you read this.")
                        wrapMode: Text.Wrap
                        color: reader.c.text
                        font.family: reader.t.font; font.pixelSize: Theme.fs(12)
                    }
                    PushButton {
                        id: loadButton
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Load images")
                        implicitHeight: 26; fontSize: 12; padding: 10
                        readonly property string command: "loadImages"
                        onClicked: reader.host.run(command)
                    }
                }
            }

            Segmented {
                visible: !!reader.cur.canSwitch
                options: [{ label: qsTr("Plain text"), value: true }, { label: qsTr("Formatted"), value: false }]
                current: !!reader.cur.plain
                itemHeight: 24; fontSize: 12
                onPicked: (v) => { if (v !== !!reader.cur.plain) reader.host.run("plainText") }
            }

            TextEdit {
                id: body
                width: Math.min(parent.width, 760)
                visible: text !== "" && !reader.cur.loading
                readOnly: true
                selectByMouse: true
                textFormat: TextEdit.RichText
                wrapMode: TextEdit.Wrap
                text: reader.cur.loading ? "" : reader.bodyHtml
                color: reader.c.text
                selectionColor: reader.c.accent
                selectedTextColor: "#FFFFFF"
                font.family: reader.t.font; font.pixelSize: Theme.fs(14)
                onLinkActivated: (link) => { if (!reader.linksOff) Mail.openLink(link, true) }
                Accessible.role: Accessible.Document
                HoverHandler { cursorShape: body.hoveredLink !== "" && !reader.linksOff ? Qt.PointingHandCursor : Qt.IBeamCursor }
            }
            Text {
                visible: !!reader.cur.empty && !reader.cur.loading && !reader.cur.error
                text: qsTr("This message has no text.")
                color: reader.c.muted
                font.family: reader.t.font; font.pixelSize: Theme.fs(13); font.italic: true
            }

            // Attachments
            Flow {
                width: parent.width
                spacing: 10
                visible: (reader.cur.attachments || []).length > 0
                Repeater {
                    model: reader.cur.attachments || []
                    delegate: Rectangle {
                        id: att
                        required property var modelData
                        width: Math.min(320, attRow.implicitWidth + 24)
                        height: 52
                        radius: reader.c.radius
                        color: attMouse.containsMouse ? Qt.darker(reader.c.card, 1.03) : reader.c.card
                        border.width: 1
                        border.color: reader.c.cardBorder
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Open %1").arg(att.modelData.name)
                        Row {
                            id: attRow
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            spacing: 10
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 18; path: Icons.doc; color: reader.c.text }
                            // Full widths, measured apart (an elided Text's implicitWidth follows its width)
                            TextMetrics { id: nameMetrics; text: att.modelData.name; font: nameText.font }
                            TextMetrics { id: sizeMetrics; text: sizeText.text; font: sizeText.font }
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(Math.ceil(Math.max(nameMetrics.advanceWidth, sizeMetrics.advanceWidth)) + 1, 320 - 24 - 28 - 34)
                                Text {
                                    id: nameText
                                    width: parent.width
                                    text: att.modelData.name
                                    elide: Text.ElideMiddle
                                    color: reader.c.text
                                    font.family: reader.t.font; font.pixelSize: Theme.fs(13)
                                }
                                Text {
                                    id: sizeText
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: att.modelData.size + (att.modelData.opensWith ? " · " + att.modelData.opensWith : "")
                                    color: reader.c.muted
                                    font.family: reader.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                            Item { width: 24; height: 24
                                anchors.verticalCenter: parent.verticalCenter
                                PathIcon { anchors.centerIn: parent; size: 15; path: Icons.download; color: reader.c.text }
                                MouseArea {
                                    id: saveMouse
                                    anchors.fill: parent
                                    z: 2
                                    hoverEnabled: true
                                    onClicked: reader.host.run("saveAttachment:" + att.modelData.index)
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Save %1 in Downloads").arg(att.modelData.name)
                                }
                                HoverTip { target: saveMouse; hovered: saveMouse.containsMouse; text: saveMouse.Accessible.name }
                            }
                        }
                        MouseArea {
                            id: attMouse
                            anchors.fill: parent
                            anchors.rightMargin: 40
                            hoverEnabled: true
                            onClicked: reader.host.run("openAttachment:" + att.modelData.index)
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: flick.right; anchors.top: flick.top; anchors.bottom: flick.bottom; visible: reader.has && needed }

    // Where a link really goes, while the pointer is on it
    Rectangle {
        visible: body.hoveredLink !== ""
        z: 5
        x: 24
        anchors.bottom: actions.top; anchors.bottomMargin: 4
        width: Math.min(linkText.implicitWidth + 16, parent.width - 48)
        height: linkText.implicitHeight + 8
        radius: reader.c.fieldRadius
        color: reader.c.card
        border.width: 1
        border.color: reader.c.cardBorder
        Text {
            id: linkText
            x: 8; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 16
            text: body.hoveredLink
            elide: Text.ElideMiddle
            color: reader.c.text
            font.family: reader.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    // What to do with it
    Rectangle {
        id: actions
        visible: reader.has && !reader.cur.loading
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        // One line, or two in a narrow reader (the icons under the replies)
        readonly property bool twoLines: replies.width + others.width + 24 + 24 + 16 > width
        height: twoLines ? 30 + 32 + 40 : 30 + 32
        color: "transparent"
        Rectangle { width: parent.width; height: 1; color: reader.c.divider }
        Row {
            id: replies
            x: 24; y: Math.round((62 - height) / 2)
            spacing: 8
            PushButton {
                id: replyButton
                primary: true
                text: reader.cur.replySecure ? qsTr("Reply, signed and encrypted") : qsTr("Reply")
                readonly property string command: "reply"
                onClicked: reader.host.run(command)
                HoverHandler { id: replyHover }
                HoverTip { target: replyButton; hovered: replyHover.hovered; commands: reader.host.commandList; command: replyButton.command; text: replyButton.text }
            }
            PushButton {
                id: replyAllButton
                visible: !!reader.cur.canReplyAll
                text: qsTr("Reply all")
                readonly property string command: "replyAll"
                onClicked: reader.host.run(command)
                HoverHandler { id: replyAllHover }
                HoverTip { target: replyAllButton; hovered: replyAllHover.hovered; commands: reader.host.commandList; command: replyAllButton.command; text: replyAllButton.text }
            }
            PushButton { text: qsTr("Forward", "send this mail on to someone else"); readonly property string command: "forward"; onClicked: reader.host.run(command) }
        }
        Row {
            id: others
            anchors.right: parent.right; anchors.rightMargin: 24
            y: (actions.twoLines ? 40 : 0) + Math.round((62 - height) / 2)
            spacing: 8
            IconButton {
                icon: Icons.printer
                name: qsTr("Print…")
                command: "print"; commands: reader.host.commandList
                onClicked: reader.host.run(command)
            }
            IconButton {
                icon: Icons.unread
                name: qsTr("Mark as unread")
                command: "markRead"; commands: reader.host.commandList
                onClicked: reader.host.run(command)
            }
            IconButton {
                icon: Icons.trash
                danger: true
                name: Mail.inTrash(reader.cur.key || "") ? qsTr("Delete for good") : qsTr("Move to Trash")
                command: "delete"; commands: reader.host.commandList
                onClicked: reader.host.run(command)
            }
        }
    }

    // Nothing open
    Column {
        visible: !reader.has
        anchors.centerIn: parent
        spacing: 8
        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 40; lineWidth: 1.4; path: Icons.inbox; color: reader.c.muted }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Mail.accounts.length ? qsTr("Pick a message to read it.") : qsTr("Mail works with Gmail, Outlook and other providers.")
            color: reader.c.muted
            font.family: reader.t.font; font.pixelSize: Theme.fs(13)
        }
        PushButton {
            visible: Mail.accounts.length === 0
            anchors.horizontalCenter: parent.horizontalCenter
            primary: true
            text: qsTr("Add an account")
            readonly property string command: "addAccount"
            onClicked: reader.host.run(command)
        }
    }
}
