import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Mail
import "Icons.js" as Icons

// Writing a message, in the reading pane: From, To (and Cc, Bcc), Subject,
// the text, attachments, and Sign and Encrypt (on when the person has a
// certificate). Recipients without a certificate are named, with a choice.
Item {
    id: compose
    required property var host
    property var draft: null
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    function tint(col, a) { const q = Qt.color(col); return Qt.rgba(q.r, q.g, q.b, a) }
    readonly property color warnInk: t.dark ? "#FCD34D" : t.style === "unix" || t.style === "gray" ? "#7A4A00" : "#B45309"

    // The message being written
    property string draftId: ""
    property string accountId: ""
    property var to: []
    property var cc: []
    property var bcc: []
    property var attachments: []        // [{ path, name, sizeText }]
    property var plainFor: []
    property bool sign: false
    property bool encrypt: false
    property string inReplyTo: ""
    property string references: ""
    property bool showCc: false
    property bool showBcc: false
    property bool dirty: false
    property bool sending: false
    // Another app started it ("Send by email", the Email portal: MailApp::fromAppDraft)
    property var fromApp: ({})
    property var appBcc: []             // hidden copies the app added: always shown, with Remove
    property string fromAppRequest: ""
    property var skipped: []
    // "Make them smaller for mail": the files as given, and the smaller copies
    property var originals: []
    property var smaller: null
    property bool shrink: true
    readonly property bool started: !!fromApp.name
    readonly property bool noAccount: Mail.accounts.length === 0 && !Mail.demo
    readonly property int pictureCount: compose.originals.filter((a) => Mail.isPicture(a.path)).length

    readonly property var identity: compose.host.certRevision >= 0 && accountId !== "" ? Mail.identityFor(accountId) : ({})
    readonly property var everyone: to.concat(cc, bcc)
    // People Mail can't encrypt to yet (and hasn't been told to skip)
    readonly property var missing: {
        if (!encrypt || compose.host.certRevision < 0) return []
        const out = [], seen = {}
        for (const a of everyone) {
            const info = Mail.recipientInfo(a)
            const e = String(info.email || "").toLowerCase()
            if (!info.valid || info.problem || info.hasCert || seen[e] || plainFor.indexOf(e) >= 0) continue
            seen[e] = true
            out.push(info)
        }
        return out
    }
    readonly property bool addressesOk: {
        for (const a of everyone) { const i = Mail.recipientInfo(a); if (!i.valid || i.problem) return false }
        return everyone.length > 0
    }
    readonly property var account: {
        for (const a of Mail.accounts) if (a.id === accountId) return a
        return null
    }

    onDraftChanged: load(draft)
    function load(d) {
        if (!d) return
        draftId = d.id || ""
        accountId = d.account || (Mail.accounts.length ? Mail.accounts[0].id : "")
        to = d.to || []
        cc = d.cc || []
        bcc = d.bcc || []
        subjectInput.text = d.subject || ""
        bodyEdit.text = d.text || ""
        fromApp = d.fromApp || ({})
        appBcc = d.appBcc || []
        fromAppRequest = d.fromAppRequest || ""
        skipped = d.skipped || []
        originals = d.originals || d.attachments || []
        shrink = d.shrink !== undefined ? !!d.shrink : true
        smaller = started && pictureCount > 0 ? Mail.smallerPictures(originals, fromAppRequest) : null
        attachments = smaller && shrink ? smaller.files : originals
        plainFor = d.plainFor || []
        sign = !!d.sign
        encrypt = !!d.encrypt
        inReplyTo = d.inReplyTo || ""
        references = d.references || ""
        showCc = cc.length > 0
        showBcc = bcc.length > 0
        sending = false
        dirty = false
        flick.contentY = 0
        // No account yet: an app's message waits in Drafts until there is one
        if (started && noAccount && draftId === "") keepAsDraft(true)
    }
    function setShrink(on) {
        shrink = on
        attachments = smaller && on ? smaller.files : originals
        dirty = true
    }
    function removeAppBcc() {
        const added = appBcc.map((a) => String(a).toLowerCase())
        bcc = bcc.filter((a) => added.indexOf(String(a).toLowerCase()) < 0)
        appBcc = []
        showBcc = bcc.length > 0
        dirty = true
    }
    function focusFirst() {
        if (to.length === 0) toField.inputItem.forceActiveFocus()
        else { bodyEdit.forceActiveFocus(); bodyEdit.cursorPosition = 0 }
    }
    function current() {
        toField.commit(); ccField.commit(); bccField.commit()
        return { id: draftId, account: accountId, to: to, cc: cc, bcc: bcc, subject: subjectInput.text, text: bodyEdit.text,
                 attachments: attachments, plainFor: plainFor, sign: sign, encrypt: encrypt,
                 inReplyTo: inReplyTo, references: references,
                 fromApp: fromApp, appBcc: appBcc, fromAppRequest: fromAppRequest, originals: originals, shrink: shrink }
    }
    function keepAsDraft(quiet) {
        draftId = Mail.saveDraft(current())
        dirty = false
        if (!quiet) compose.host.toast(qsTr("Saved as a draft on this computer."))
    }
    function discard() {
        if (draftId !== "") Mail.discardDraft(draftId)
        if (fromAppRequest !== "") Mail.forgetFromApp(fromAppRequest)
        compose.host.closeCompose()
    }
    function send() {
        const d = current()
        if (missing.length > 0) return
        sending = true
        Mail.send(d)
    }
    function addFiles(paths) {
        const list = attachments.slice()
        for (const p of paths) {
            const info = Mail.fileInfo(p)
            if (info.exists && !list.some(a => a.path === info.path)) list.push(info)
        }
        attachments = list
        originals = list
        smaller = null
        dirty = true
    }
    function removeEverywhere(email) {
        const e = email.toLowerCase()
        const keep = (list) => list.filter(a => String(Mail.recipientInfo(a).email || "").toLowerCase() !== e)
        to = keep(to); cc = keep(cc); bcc = keep(bcc)
        dirty = true
    }

    Connections {
        target: Mail
        function onSendFinished(ok, text) {
            if (!compose.sending) return
            compose.sending = false
            compose.host.toast(text)
            if (ok && compose.fromAppRequest !== "") Mail.forgetFromApp(compose.fromAppRequest)
            if (ok) compose.host.closeCompose()
        }
    }

    DropArea {
        anchors.fill: parent
        onDropped: (drop) => {
            if (!drop.hasUrls) return
            compose.addFiles(drop.urls.map(u => decodeURIComponent(String(u).replace(/^file:\/\//, ""))))
            drop.acceptProposedAction()
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 36
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 24; y: 18
            width: flick.width - 48
            spacing: 14

            // Which app started it, and the promise
            Rectangle {
                visible: compose.started
                width: parent.width
                height: startedRow.implicitHeight + 20
                radius: compose.c.radius
                color: compose.c.mono ? compose.c.card : compose.tint("#DB2777", 0.08)
                border.width: 1; border.color: compose.c.mono ? compose.t.cText : compose.tint("#DB2777", 0.25)
                Row {
                    id: startedRow
                    x: 12; y: 10
                    width: parent.width - 24
                    spacing: 10
                    Rectangle {
                        width: 30; height: 30
                        radius: compose.c.square ? 0 : 8
                        color: compose.c.mono ? "transparent" : compose.tint("#DB2777", compose.t.dark ? 0.3 : 0.16)
                        border.width: compose.c.mono ? 1 : 0; border.color: compose.t.cText
                        PathIcon { anchors.centerIn: parent; size: 17; path: Icons.info; color: compose.c.mono ? compose.t.cText : compose.t.dark ? "#F9A8D4" : "#BE185D" }
                    }
                    Column {
                        width: parent.width - 40
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: qsTr("%1 started this message.").arg(compose.fromApp.name || "")
                            color: compose.c.text; font.family: compose.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: qsTr("Nothing is sent until you press Send. You can change everything.")
                                  + (compose.skipped.length ? " " + qsTr("Not attached (too big, or not a file): %1.").arg(compose.skipped.join(", ")) : "")
                            color: compose.c.muted; font.family: compose.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
            }

            // No account yet: the message waits in Drafts
            Rectangle {
                visible: compose.started && compose.noAccount
                width: parent.width
                height: noAccountCol.implicitHeight + 24
                radius: compose.c.radius
                color: compose.c.mono ? compose.c.card : compose.tint("#2563EB", compose.t.dark ? 0.16 : 0.07)
                border.width: 1; border.color: compose.c.mono ? compose.t.cText : compose.tint("#2563EB", 0.25)
                Row {
                    x: 12; y: 12
                    width: parent.width - 24
                    spacing: 12
                    FxIcon { id: mailIcon; size: 40; iconId: "mail" }
                    Column {
                        id: noAccountCol
                        width: parent.width - mailIcon.width - 12
                        spacing: 6
                        Text {
                            text: qsTr("No mail account on this computer yet")
                            color: compose.c.mono ? compose.t.cText : compose.t.dark ? "#93C5FD" : "#1D4ED8"
                            font.family: compose.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                            font.capitalization: Font.AllUppercase; font.letterSpacing: 0.3
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: {
                                const n = compose.originals.length
                                if (n === 0) return qsTr("The message waits in Drafts until you add an account. Then press Send.")
                                const what = compose.pictureCount === n ? (n === 1 ? qsTr("its photo") : n === 2 ? qsTr("its two photos") : n === 3 ? qsTr("its three photos") : qsTr("its %1 photos").arg(n))
                                                                        : (n === 1 ? qsTr("its file") : qsTr("its %1 files").arg(n))
                                return qsTr("The message waits in Drafts, with %1, until you add an account. Then press Send.").arg(what)
                            }
                            color: compose.c.text; font.family: compose.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        Row {
                            width: parent.width
                            spacing: 6
                            Repeater {
                                model: [{ id: "google", t: qsTr("Gmail"), s: qsTr("sign in on its page") }, { id: "microsoft", t: qsTr("Outlook"), s: qsTr("sign in on its page") },
                                        { id: "other", t: qsTr("Other"), s: qsTr("address and password") }]
                                delegate: Rectangle {
                                    required property var modelData
                                    width: (parent.width - 12) / 3; height: 44
                                    radius: compose.c.square ? 0 : 8
                                    color: tileMouse.containsMouse ? compose.c.hover : compose.c.card
                                    border.width: 1; border.color: compose.c.cardBorder
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Add a %1 account").arg(modelData.t)
                                    Column {
                                        x: 10; anchors.verticalCenter: parent.verticalCenter
                                        spacing: 1
                                        Text { text: modelData.t; color: compose.c.text; font.family: compose.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                        Text { text: modelData.s; color: compose.c.muted; font.family: compose.t.font; font.pixelSize: Theme.fs(10.5) }
                                    }
                                    MouseArea { id: tileMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: compose.host.addAccount(modelData.id) }
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                width: parent.width
                height: Math.ceil(card.implicitHeight)
                radius: compose.c.radius
                color: compose.c.card
                clip: true
                // The outline above the rows, so nothing covers it
                Rectangle {
                    z: 5
                    anchors.fill: parent
                    radius: parent.radius
                    color: "transparent"
                    border.width: 1
                    border.color: compose.c.cardBorder
                }

                Column {
                    id: card
                    width: parent.width

                    // From
                    Item {
                        visible: !compose.noAccount || !compose.started
                        width: parent.width; height: visible ? 44 : 0
                        Text { x: 14; width: 56; anchors.verticalCenter: parent.verticalCenter; text: qsTr("From", "the sender"); color: compose.c.muted; font.family: compose.t.font; font.pixelSize: Theme.fs(13) }
                        Text {
                            visible: Mail.accounts.length < 2
                            x: 80; width: parent.width - x - 14
                            anchors.verticalCenter: parent.verticalCenter
                            elide: Text.ElideRight
                            text: compose.account ? (compose.account.name ? compose.account.name + " <" + compose.account.email + ">" : compose.account.email) + " · " + compose.account.label : ""
                            color: compose.c.text
                            font.family: compose.t.font; font.pixelSize: Theme.fs(13)
                        }
                        Dropdown {
                            visible: Mail.accounts.length > 1
                            x: 80; width: Math.min(420, parent.width - x - 14)
                            anchors.verticalCenter: parent.verticalCenter
                            menu: compose.host.menu
                            options: Mail.accounts.map(a => ({ value: a.id, label: (a.name ? a.name + " <" + a.email + ">" : a.email) + " · " + a.label }))
                            current: compose.accountId
                            onPicked: (v) => { compose.accountId = v; compose.dirty = true }
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: compose.c.divider }
                    }
                    // To, with Cc and Bcc on request
                    Item {
                        width: parent.width; height: Math.max(44, toField.implicitHeight + 20)
                        Text { x: 14; y: 14; text: qsTr("To"); color: compose.c.muted; font.family: compose.t.font; font.pixelSize: Theme.fs(13) }
                        RecipientField {
                            id: toField
                            x: 80; y: 10
                            width: parent.width - x - 14 - ccLinks.width - 8
                            name: qsTr("To")
                            addresses: compose.to
                            encrypt: compose.encrypt
                            plainFor: compose.plainFor
                            revision: compose.host.certRevision
                            onEdited: (list) => { compose.to = list; compose.dirty = true }
                        }
                        Row {
                            id: ccLinks
                            anchors.right: parent.right; anchors.rightMargin: 14; y: 14
                            spacing: 10
                            Repeater {
                                model: [{ id: "cc", label: qsTr("Cc"), on: compose.showCc }, { id: "bcc", label: qsTr("Bcc"), on: compose.showBcc }]
                                delegate: Text {
                                    required property var modelData
                                    visible: !modelData.on
                                    text: modelData.label
                                    color: compose.c.accent
                                    font.family: compose.t.font; font.pixelSize: Theme.fs(12)
                                    MouseArea {
                                        anchors.fill: parent; anchors.margins: -4
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: { if (parent.modelData.id === "cc") compose.showCc = true; else compose.showBcc = true }
                                    }
                                }
                            }
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: compose.c.divider }
                    }
                    Item {
                        visible: compose.showCc
                        width: parent.width; height: visible ? Math.max(44, ccField.implicitHeight + 20) : 0
                        Text { x: 14; y: 14; text: qsTr("Cc"); color: compose.c.muted; font.family: compose.t.font; font.pixelSize: Theme.fs(13) }
                        RecipientField {
                            id: ccField
                            x: 80; y: 10
                            width: parent.width - x - 14
                            name: qsTr("Cc")
                            addresses: compose.cc
                            encrypt: compose.encrypt
                            plainFor: compose.plainFor
                            revision: compose.host.certRevision
                            onEdited: (list) => { compose.cc = list; compose.dirty = true }
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: compose.c.divider }
                    }
                    Item {
                        visible: compose.showBcc || compose.appBcc.length > 0
                        width: parent.width; height: visible ? Math.max(44, bccField.implicitHeight + 20) + (appBccNote.visible ? appBccNote.height + 4 : 0) : 0
                        // A hidden copy the app added: never hidden from you
                        Rectangle {
                            anchors.fill: parent; anchors.margins: 1
                            visible: compose.appBcc.length > 0
                            color: compose.c.mono ? "transparent" : compose.tint(compose.c.warn, compose.t.dark ? 0.16 : 0.10)
                            border.width: compose.c.mono ? 1 : 0; border.color: compose.t.cText
                        }
                        Text { x: 14; y: 14; text: qsTr("Bcc"); color: compose.appBcc.length > 0 && !compose.c.mono ? compose.warnInk : compose.c.muted; font.family: compose.t.font; font.pixelSize: Theme.fs(13); font.weight: compose.appBcc.length > 0 ? Font.DemiBold : Font.Normal }
                        Row {
                            id: appBccNote
                            visible: compose.appBcc.length > 0
                            x: 80; y: Math.max(44, bccField.implicitHeight + 20) - 8
                            spacing: 10
                            Text {
                                width: Math.min(implicitWidth, parent.parent.width - 80 - 90)
                                elide: Text.ElideRight
                                text: qsTr("%1 added a hidden copy: a hidden copy goes there").arg(compose.fromApp.name || qsTr("The app"))
                                color: compose.c.mono ? compose.t.cText : compose.warnInk
                                font.family: compose.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Text {
                                text: qsTr("Remove")
                                color: compose.c.mono ? compose.t.cText : compose.warnInk
                                font.family: compose.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.underline: compose.c.mono
                                MouseArea {
                                    anchors.fill: parent; anchors.margins: -4
                                    cursorShape: Qt.PointingHandCursor
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Remove the hidden copy %1 added").arg(compose.fromApp.name || "")
                                    onClicked: compose.removeAppBcc()
                                }
                            }
                        }
                        RecipientField {
                            id: bccField
                            x: 80; y: 10
                            width: parent.width - x - 14
                            name: qsTr("Bcc")
                            addresses: compose.bcc
                            encrypt: compose.encrypt
                            plainFor: compose.plainFor
                            revision: compose.host.certRevision
                            onEdited: (list) => { compose.bcc = list; compose.dirty = true }
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: compose.c.divider }
                    }
                    // Subject
                    Item {
                        width: parent.width; height: 44
                        TextInput {
                            id: subjectInput
                            x: 14; width: parent.width - 28
                            anchors.verticalCenter: parent.verticalCenter
                            clip: true
                            color: compose.c.text
                            selectionColor: compose.c.accent
                            selectedTextColor: "#FFFFFF"
                            selectByMouse: true
                            font.family: compose.t.font; font.pixelSize: Theme.fs(13)
                            Accessible.name: qsTr("Subject")
                            onTextEdited: compose.dirty = true
                            KeyNavigation.tab: bodyEdit
                            SpellCheck { field: "mail/subject"; place: qsTr("Mail’s subject"); app: "Mail"; ignoreLabel: qsTr("Ignore it in this message") }
                        }
                        Text {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            visible: subjectInput.text === "" && !subjectInput.activeFocus
                            text: qsTr("Subject")
                            color: compose.c.muted
                            font.family: compose.t.font; font.pixelSize: Theme.fs(13)
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: compose.c.divider }
                    }
                    // The text
                    Item {
                        width: parent.width
                        // An app's message keeps its pictures and the buttons in view
                        height: Math.round(compose.started ? Math.max(110, bodyEdit.implicitHeight + 24)
                                                           : Math.max(200, bodyEdit.implicitHeight + 24, flick.height - 330 - extras.implicitHeight))
                        TextEdit {
                            id: bodyEdit
                            x: 14; y: 12
                            width: parent.width - 28
                            height: parent.height - 24
                            wrapMode: TextEdit.Wrap
                            textFormat: TextEdit.PlainText
                            selectByMouse: true
                            color: compose.c.text
                            selectionColor: compose.c.accent
                            selectedTextColor: "#FFFFFF"
                            font.family: compose.t.font; font.pixelSize: Theme.fs(14)
                            Accessible.role: Accessible.EditableText
                            Accessible.name: qsTr("Message")
                            onTextChanged: if (activeFocus) compose.dirty = true
                            // (the lines quoted from the message answered aren't the writer's: not checked)
                            SpellCheck { field: "mail/body"; place: qsTr("Mail’s message text"); app: "Mail"; ignoreLabel: qsTr("Ignore it in this message"); skipQuotes: true }
                        }
                        MouseArea { anchors.fill: parent; z: -1; cursorShape: Qt.IBeamCursor; onClicked: bodyEdit.forceActiveFocus() }
                    }
                    // An app's pictures, as pictures, and "Make them smaller for mail"
                    Item {
                        visible: compose.started && compose.pictureCount > 0
                        width: parent.width
                        height: visible ? 138 : 0
                        Row {
                            x: 14; y: 4
                            spacing: 8
                            Repeater {
                                model: compose.originals.filter((a) => Mail.isPicture(a.path)).slice(0, 4)
                                delegate: Rectangle {
                                    required property var modelData
                                    width: 112; height: 122
                                    radius: compose.c.square ? 0 : 8
                                    color: compose.c.card
                                    border.width: 1; border.color: compose.c.cardBorder
                                    clip: true
                                    Image {
                                        x: 1; y: 1; width: parent.width - 2; height: 70
                                        source: "file://" + modelData.path
                                        sourceSize: Qt.size(224, 140)
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true
                                    }
                                    Column {
                                        x: 8; y: 76
                                        width: parent.width - 16
                                        spacing: 1
                                        Text { width: parent.width; elide: Text.ElideMiddle; text: modelData.name; color: compose.c.text; font.family: compose.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                                        Text { width: parent.width; elide: Text.ElideRight; text: modelData.sizeText + " · " + qsTr("from %1").arg(compose.fromApp.name); color: compose.c.muted; font.family: compose.t.font; font.pixelSize: Theme.fs(10) }
                                    }
                                }
                            }
                        }
                        Rectangle {
                            visible: !!compose.smaller && compose.smaller.pictures > 0
                            anchors.right: parent.right; anchors.rightMargin: 14; y: 4
                            width: Math.min(230, parent.width - 14 - Math.min(4, compose.pictureCount) * 120 - 14); height: 122
                            radius: compose.c.square ? 0 : 8
                            color: compose.c.card
                            border.width: 1; border.color: compose.c.cardBorder
                            Column {
                                x: 12; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 24
                                spacing: 8
                                Row {
                                    spacing: 8
                                    Toggle { anchors.verticalCenter: parent.verticalCenter; checked: compose.shrink; name: qsTr("Make them smaller for mail"); onToggled: (on) => compose.setShrink(on) }
                                    Text { anchors.verticalCenter: parent.verticalCenter; width: parent.parent.width - 46; wrapMode: Text.Wrap; text: qsTr("Make them smaller for mail"); color: compose.c.text; font.family: compose.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                }
                                Text {
                                    width: parent.width; wrapMode: Text.Wrap
                                    text: compose.smaller ? qsTr("%1 → %2, 1600 pixels across").arg(compose.smaller.beforeText).arg(compose.smaller.afterText) : ""
                                    color: compose.c.muted; font.family: compose.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                        }
                    }
                    // Attachments
                    Flow {
                        x: 14
                        width: parent.width - 28
                        spacing: 8
                        visible: compose.attachments.length > 0 && !(compose.started && compose.pictureCount > 0 && compose.pictureCount === compose.originals.length)
                        bottomPadding: 12
                        Repeater {
                            model: compose.attachments
                            delegate: Rectangle {
                                id: file
                                required property var modelData
                                required property int index
                                height: 28
                                width: fileRow.implicitWidth + 18
                                radius: compose.c.chipRadius
                                color: compose.c.segBg
                                border.width: compose.c.mono ? 1 : 0
                                border.color: "#000000"
                                Row {
                                    id: fileRow
                                    x: 9; anchors.verticalCenter: parent.verticalCenter
                                    spacing: 6
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; path: Icons.clip; color: compose.c.text }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: file.modelData.name + " · " + file.modelData.sizeText
                                        color: compose.c.text
                                        font.family: compose.t.font; font.pixelSize: Theme.fs(12)
                                    }
                                    PathIcon {
                                        anchors.verticalCenter: parent.verticalCenter
                                        size: 10; lineWidth: 2.4; path: Icons.close; color: compose.c.muted
                                        MouseArea {
                                            anchors.fill: parent; anchors.margins: -5
                                            Accessible.role: Accessible.Button
                                            Accessible.name: qsTr("Remove %1").arg(file.modelData.name)
                                            onClicked: { const l = compose.attachments.slice(); l.splice(file.index, 1); compose.attachments = l; compose.dirty = true }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    // Sign, Encrypt, and sending
                    Item {
                        width: parent.width; height: 52
                        Rectangle { width: parent.width; height: 1; color: compose.c.divider }
                        Row {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            spacing: 14
                            Row {
                                spacing: 8
                                Toggle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: qsTr("Sign")
                                    checked: compose.sign
                                    enabled: !!compose.identity.canSign
                                    onToggled: (on) => { compose.sign = on; compose.dirty = true }
                                }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Sign"); color: compose.c.text; opacity: compose.identity.canSign ? 1 : 0.5; font.family: compose.t.font; font.pixelSize: Theme.fs(13) }
                            }
                            Row {
                                spacing: 8
                                Toggle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: qsTr("Encrypt")
                                    checked: compose.encrypt
                                    enabled: !!compose.identity.canEncrypt
                                    onToggled: (on) => { compose.encrypt = on; compose.dirty = true }
                                }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Encrypt"); color: compose.c.text; opacity: compose.identity.canEncrypt ? 1 : 0.5; font.family: compose.t.font; font.pixelSize: Theme.fs(13) }
                            }
                            PushButton {
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Attach…")
                                onClicked: compose.host.picker.open((paths) => compose.addFiles(paths))
                            }
                        }
                        Row {
                            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            PushButton { text: qsTr("Discard"); onClicked: compose.discard() }
                            PushButton { text: compose.noAccount ? qsTr("Keep as draft") : qsTr("Save draft"); onClicked: { compose.keepAsDraft(false); compose.host.closeCompose() } }
                            PushButton {
                                primary: true
                                padding: 16
                                text: compose.sending ? qsTr("Sending…") : qsTr("Send")
                                enabled: !compose.sending && compose.addressesOk && compose.missing.length === 0 && compose.accountId !== ""
                                onClicked: compose.send()
                            }
                        }
                    }
                }
            }

            Column {
                id: extras
                width: parent.width
                spacing: 14

                // Recipients without a certificate
                Repeater {
                    model: compose.missing
                    delegate: Banner {
                        id: miss
                        required property var modelData
                        readonly property string who: modelData.name ? modelData.name.split(" ")[0] : modelData.email
                        width: extras.width
                        kind: "warn"
                        title: qsTr("Mail can’t encrypt to %1 yet").arg(modelData.email)
                        body: qsTr("There’s no certificate for this address. Ask %1 to send you any signed message once; Mail keeps the certificate that comes with it. Or send without encryption to %1 only.").arg(who)
                        PushButton {
                            text: qsTr("Remove %1").arg(miss.who)
                            implicitHeight: 26; fontSize: 12; padding: 10
                            onClicked: compose.removeEverywhere(miss.modelData.email)
                        }
                        PushButton {
                            text: qsTr("Send unencrypted to %1").arg(miss.who)
                            implicitHeight: 26; fontSize: 12; padding: 10
                            onClicked: { compose.plainFor = compose.plainFor.concat([String(miss.modelData.email).toLowerCase()]); compose.dirty = true }
                        }
                    }
                }
                Text {
                    width: parent.width
                    visible: compose.encrypt && compose.plainFor.length > 0
                    text: qsTr("Without encryption to: %1.").arg(compose.plainFor.join(", ")) + " "
                          + (compose.sign ? qsTr("It's still signed.") : "")
                    wrapMode: Text.Wrap
                    color: compose.c.muted
                    font.family: compose.t.font; font.pixelSize: Theme.fs(12)
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: compose.plainFor = [] }
                }
                Text {
                    width: parent.width
                    text: compose.identity.canSign && compose.sign
                          ? qsTr("Signing uses your certificate “%1” from Control Panel › Certificates.").arg(compose.identity.name)
                          : (compose.identity.problem || (compose.sign ? "" : qsTr("Not signed: people can't check it came from you.")))
                    visible: text !== ""
                    wrapMode: Text.Wrap
                    color: compose.c.muted
                    font.family: compose.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: flick.right; anchors.top: flick.top; anchors.bottom: flick.bottom }
}
