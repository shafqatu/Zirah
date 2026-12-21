import QtQuick
import Zirah.Ui
import Zirah.Whiteboard

// Share (board menu › Share…, or the Share button): the board, for a while,
// with people on the same network (share.h). Before: one's name and what
// guests may do. While sharing: the link, who wants in (with their computer,
// whether it's the one they used before, their organization certificate, and
// a code to compare), who is on the board under the name the host gives them,
// and Stop Sharing, which takes the board off everyone else's screen. What the
// organization sets (policy.h) is fixed here and says so.
Sheet {
    id: sheet
    readonly property var share: WhiteboardApp.share
    readonly property var policy: WhiteboardApp.policy
    readonly property bool on: share.state === "hosting"
    readonly property bool barred: !on && !policy.allowSharing
    // The organization's limits, in words
    readonly property string limits: {
        const l = []
        if (policy.maxGuests === 1) l.push(qsTr("One person can join."))
        else if (policy.maxGuests > 1) l.push(qsTr("Up to %1 people can join.").arg(policy.maxGuests))
        if (on && share.endsAt && !isNaN(share.endsAt.getTime()))
            l.push(qsTr("Sharing stops by itself at %1.").arg(share.endsAt.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)))
        else if (policy.sharingTimeLimit === 1) l.push(qsTr("Sharing stops by itself after a minute."))
        else if (policy.sharingTimeLimit > 1) l.push(qsTr("Sharing stops by itself after %1 minutes.").arg(policy.sharingTimeLimit))
        if (policy.networksLimited) l.push(qsTr("Only people on your organization's networks can join."))
        if (policy.requireVerifiedGuests) l.push(qsTr("Only people with your organization's certificate can join."))
        return l.join(" ")
    }
    title: on ? qsTr("Sharing") : qsTr("Share This Board")
    subtitle: WhiteboardApp.board.name
    cardWidth: 520

    property bool copied: false
    Timer { id: copiedTimer; interval: 2000; onTriggered: sheet.copied = false }
    onVisibleChanged: if (visible && !on) nameField.text = policy.useAccountName ? share.defaultName() : (WhiteboardApp.settings.shareName || share.defaultName())

    component Note: Text {
        width: parent.width
        wrapMode: Text.Wrap
        color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    component Label: Text {
        color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
    }
    component Switch: Item {
        id: sw
        property string label
        property string note
        property bool checked
        property bool fixed: false          // set by the organization
        signal toggled(bool on)
        width: parent.width; height: 40
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 60
            spacing: 2
            Label { text: sw.label }
            Text {
                width: parent.width
                text: sw.fixed ? qsTr("Set by your organization.") : sw.note
                wrapMode: Text.Wrap; color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Toggle {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            name: sw.label
            checked: sw.checked
            enabled: !sw.fixed
            onToggled: (on) => sw.toggled(on)
        }
    }

    // ---- sharing turned off by the organization ----
    Text {
        objectName: "shareBarred"
        visible: sheet.barred
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("Your organization has turned off sharing on this computer.")
        color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
    }
    Note {
        visible: sheet.barred
        text: qsTr("Ask your IT department if you need to share boards. You can still present, export and print them.")
    }
    // ---- before sharing ----
    Note {
        visible: !sheet.on && !sheet.barred
        text: qsTr("People on your network join with a link you send them, and you let each one in. Nothing goes through the internet or a server. When you stop sharing, the board leaves their screens.")
    }
    StyleRow {
        visible: !sheet.on && !sheet.barred
        label: qsTr("Your name")
        width: parent.width
        Field {
            id: nameField
            objectName: "shareName"
            width: parent.width
            name: qsTr("Your name")
            placeholder: qsTr("So others know who is sharing")
            input.readOnly: sheet.policy.useAccountName
            onAccepted: startButton.clicked()
        }
    }
    Note {
        visible: !sheet.on && !sheet.barred && sheet.policy.useAccountName
        text: qsTr("Your account's name, as your organization sets.")
    }
    // ---- while sharing ----
    Column {
        visible: sheet.on
        width: parent.width
        spacing: 6
        Label { text: qsTr("Send this link to the people you want to join") }
        Row {
            width: parent.width
            spacing: 8
            Field {
                id: linkField
                width: parent.width - copyButton.width - 8
                mono: true
                name: qsTr("Link")
                text: sheet.share.link
                input.readOnly: true
                onTextChanged: input.cursorPosition = 0
            }
            PushButton {
                id: copyButton
                anchors.verticalCenter: parent.verticalCenter
                text: sheet.copied ? qsTr("Copied") : qsTr("Copy Link")
                primary: !sheet.copied
                onClicked: { sheet.share.copyLink(); sheet.copied = true; copiedTimer.restart() }
            }
        }
        Note { text: qsTr("It works while you share, on this network or your VPN. Each time you share, the link is new.") }
    }
    Column {
        visible: sheet.on
        width: parent.width
        spacing: 4
        Label {
            text: sheet.share.people.length === 0 ? qsTr("No one has joined yet") : qsTr("People")
            color: sheet.share.people.length === 0 ? Tokens.muted : Tokens.text
        }
        Repeater {
            model: sheet.share.people
            delegate: Item {
                id: person
                required property var modelData
                required property int index
                readonly property var p: modelData
                readonly property bool warn: p.device === "other"
                property bool renaming: false
                objectName: "person_" + index
                width: parent.width; height: Math.max(44, details.implicitHeight + 12)
                Avatar {
                    id: face
                    anchors.verticalCenter: parent.verticalCenter
                    size: 28
                    name: person.p.name
                }
                Column {
                    id: details
                    anchors.left: face.right; anchors.leftMargin: 10
                    anchors.right: buttons.left; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    // The name the host decides: what they typed (or their certificate's), which the host can correct
                    Row {
                        width: parent.width
                        spacing: 6
                        visible: !person.renaming
                        Label {
                            objectName: "personName"
                            width: Math.min(implicitWidth, parent.width - (badge.visible ? badge.width + 6 : 0) - renameButton.width - 6)
                            elide: Text.ElideRight
                            text: person.p.name
                        }
                        Rectangle {
                            id: badge
                            objectName: "personVerified"
                            visible: !!person.p.verified
                            anchors.verticalCenter: parent.verticalCenter
                            width: badgeText.implicitWidth + 10; height: 16; radius: 8
                            color: Qt.alpha(Tokens.ok, 0.16)
                            Text {
                                id: badgeText
                                anchors.centerIn: parent
                                text: qsTr("✓ Verified")
                                color: Tokens.ok; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                            }
                        }
                        Text {
                            id: renameButton
                            objectName: "personRename"
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Rename")
                            color: renameMouse.containsMouse ? Tokens.text : Tokens.hi
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Rename %1").arg(person.p.name)
                            MouseArea {
                                id: renameMouse
                                anchors.fill: parent; anchors.margins: -4
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: { renameField.text = person.p.name; person.renaming = true; renameField.input.forceActiveFocus(); renameField.input.selectAll() }
                            }
                        }
                    }
                    Field {
                        id: renameField
                        objectName: "personRenameField"
                        visible: person.renaming
                        width: parent.width
                        name: qsTr("Name on the board")
                        onAccepted: { sheet.share.rename(person.p.peer, text); person.renaming = false }
                        input.onActiveFocusChanged: if (!input.activeFocus && person.renaming) { sheet.share.rename(person.p.peer, text); person.renaming = false }
                        Keys.onEscapePressed: person.renaming = false
                    }
                    // Who they are: the computer, and whether it's the one this name came from before
                    Text {
                        objectName: "personWho"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: {
                            const p = person.p
                            const l = []
                            if (p.computer) l.push(p.address ? qsTr("%1 (%2)").arg(p.computer).arg(p.address) : p.computer)
                            else if (p.address) l.push(p.address)
                            if (p.typed && p.typed !== p.name) l.push(qsTr("typed “%1”").arg(p.typed))
                            if (p.waiting && p.code) l.push(qsTr("code %1").arg(p.code.replace(" ", "\u00a0")))
                            return l.join(" · ")
                        }
                        color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Text {
                        objectName: "personStatus"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: {
                            const p = person.p
                            const l = []
                            if (p.waiting) l.push(qsTr("Wants to join"))
                            if (p.verified) l.push(p.issuer ? qsTr("Certificate from %1").arg(p.issuer) : qsTr("Organization certificate"))
                            else if (p.device === "same") l.push(p.knownAs && p.knownAs !== p.name ? qsTr("The computer %1 used before").arg(p.knownAs) : qsTr("Same computer as before"))
                            else if (p.device === "other") l.push(qsTr("Not the computer %1 used before").arg(p.knownAs))
                            else if (p.device === "new") l.push(qsTr("First time from this computer"))
                            if (!p.waiting && !p.verified && p.device !== "other") l.push(qsTr("On the board"))
                            return l.join(" · ")
                        }
                        color: person.warn ? Tokens.err : person.p.waiting ? Tokens.hi : Tokens.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                        font.weight: person.warn ? Font.DemiBold : Font.Normal
                    }
                }
                Row {
                    id: buttons
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    PushButton {
                        text: person.p.waiting ? qsTr("Turn Away") : qsTr("Remove")
                        onClicked: sheet.share.turnAway(person.p.peer)
                    }
                    PushButton {
                        objectName: "personLetIn"
                        visible: !!person.p.waiting
                        primary: !person.warn
                        text: qsTr("Let In")
                        onClicked: {
                            if (person.renaming) sheet.share.rename(person.p.peer, renameField.text)
                            sheet.share.allow(person.p.peer)
                        }
                    }
                }
            }
        }
        Note {
            visible: sheet.share.people.some((p) => p.waiting)
            text: qsTr("If you aren't sure who it is, ask them to read you the code on their screen.")
        }
    }

    Switch {
        objectName: "guestsEditSwitch"
        visible: !sheet.barred
        label: qsTr("Guests can draw and change things")
        note: qsTr("Off: they only watch.")
        fixed: sheet.policy.guestsEditFixed
        checked: fixed ? sheet.policy.guestsCanEdit : sheet.share.guestsEdit
        onToggled: (on) => sheet.share.guestsEdit = on
    }
    Switch {
        objectName: "guestsKeepSwitch"
        visible: !sheet.barred
        label: qsTr("Guests may keep a copy")
        note: qsTr("Export, print, copy, and keep the board when sharing ends. Off: it stays on your computer.")
        fixed: sheet.policy.guestsKeepFixed
        checked: fixed ? sheet.policy.guestsCanKeepCopy : sheet.share.guestsKeep
        onToggled: (on) => sheet.share.guestsKeep = on
    }
    Switch {
        objectName: "watermarkSwitch"
        visible: !sheet.barred
        label: qsTr("Watermark guests' screens")
        note: qsTr("Their name and the time, faintly across the board, so a photo of the screen shows whose it was.")
        fixed: sheet.policy.guestWatermark
        checked: fixed || sheet.share.guestsWatermark
        onToggled: (on) => sheet.share.guestsWatermark = on
    }
    Note {
        objectName: "shareLimits"
        visible: !sheet.barred && sheet.limits !== ""
        text: sheet.limits
    }

    Note {
        visible: !sheet.on && sheet.share.why !== ""
        color: Tokens.err
        text: sheet.share.why
    }
    Rectangle { width: parent.width; height: 1; color: Tokens.line }
    Item {
        width: parent.width; height: 32
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton {
                text: sheet.on ? qsTr("Done") : sheet.barred ? qsTr("OK") : qsTr("Cancel")
                primary: sheet.barred
                onClicked: sheet.close()
            }
            PushButton {
                id: startButton
                objectName: "startSharing"
                visible: !sheet.on && !sheet.barred
                primary: true
                text: qsTr("Start Sharing")
                onClicked: {
                    const name = nameField.text.trim()
                    if (name) WhiteboardApp.set("shareName", name)
                    sheet.share.start(name)
                }
            }
            PushButton {
                visible: sheet.on
                danger: true
                text: qsTr("Stop Sharing")
                onClicked: { sheet.share.stop(); sheet.close() }
            }
        }
    }
}
