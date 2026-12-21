import QtQuick
import Zirah.Ui
import Zirah.Whiteboard

// Join (board menu › Join a Board…, or a shared board's link opened): the link
// and one's name, then waiting to be let in (share.h), with a code the host
// sees too. If the host's organization asks for its certificate and the one
// here is locked, its password (a file) or PIN (a smart card) is asked for
// first; it signs once and isn't kept. Also what is shown when
// sharing ends: why, and Keep a Copy when the host allowed it.
Sheet {
    id: sheet
    readonly property var share: WhiteboardApp.share
    readonly property var policy: WhiteboardApp.policy
    readonly property bool trying: share.state === "joining"
    readonly property bool ended: share.state === "ended"
    readonly property bool barred: !trying && !ended && !policy.allowJoining     // the organization turned joining off
    readonly property bool asking: trying && share.certificateAsks !== ""        // the certificate's password or PIN
    readonly property bool askingPin: share.certificateAsks === "pin"
    property bool askedToJoin: false     // this sheet was opened to join (not to say sharing ended)
    title: ended ? (askedToJoin ? qsTr("Couldn't Join") : qsTr("Sharing Ended")) : qsTr("Join a Board")
    cardWidth: 480

    function openWith(link) {
        askedToJoin = true
        if (share.state === "ended") share.dismiss()
        linkField.text = link || share.linkOnClipboard()
        nameField.text = policy.useAccountName ? share.defaultName() : (WhiteboardApp.settings.shareName || share.defaultName())
        open()
        if (linkField.text) nameField.input.forceActiveFocus()
        else linkField.input.forceActiveFocus()
    }
    function showEnded() { askedToJoin = false; open() }
    function join() {
        const name = nameField.text.trim()
        if (!share.isLink(linkField.text) || !name) return
        WhiteboardApp.set("shareName", name)
        share.join(linkField.text, name)
    }
    function unlock() {
        const typed = secretField.text
        secretField.text = ""
        share.unlockCertificate(typed)
    }
    onClosed: {
        secretField.text = ""
        if (trying) share.leave()
        if (share.state === "ended") share.dismiss()
    }
    Connections {
        target: sheet.share
        function onStateChanged() {
            if (sheet.share.state === "guest") sheet.close()
            else if (sheet.asking && sheet.visible && !secretField.input.activeFocus) secretField.input.forceActiveFocus()
        }
    }

    component Note: Text {
        width: parent.width
        wrapMode: Text.Wrap
        color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }

    Text {
        objectName: "joinBarred"
        visible: sheet.barred
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("Your organization has turned off joining shared boards on this computer.")
        color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
    }
    Note {
        visible: sheet.barred
        text: qsTr("Ask your IT department if you need to join someone's board.")
    }
    Note {
        visible: !sheet.ended && !sheet.trying && !sheet.barred
        text: qsTr("Paste the link the person sharing sent you. They let you in, and the board is on your screen while they share.")
    }
    StyleRow {
        visible: !sheet.ended && !sheet.trying && !sheet.barred
        label: qsTr("Link")
        width: parent.width
        Field {
            id: linkField
            width: parent.width
            mono: true
            name: qsTr("Link")
            placeholder: "zirah-whiteboard://join?…"
            warn: text !== "" && !sheet.share.isLink(text)
            onAccepted: sheet.join()
        }
    }
    StyleRow {
        visible: !sheet.ended && !sheet.trying && !sheet.barred
        label: qsTr("Your name")
        width: parent.width
        Field {
            id: nameField
            objectName: "joinName"
            width: parent.width
            name: qsTr("Your name")
            placeholder: qsTr("So they know who is asking")
            input.readOnly: sheet.policy.useAccountName
            onAccepted: sheet.join()
        }
    }
    Note {
        visible: !sheet.ended && !sheet.trying && !sheet.barred && sheet.policy.useAccountName
        text: qsTr("Your account's name, as your organization sets.")
    }
    Item {
        visible: sheet.trying && !sheet.asking
        width: parent.width; height: 56
        BusyDots { id: dots; anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter }
        Text {
            anchors.left: dots.right; anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.Wrap
            text: sheet.share.waitingForHost ? qsTr("Waiting for %1 to let you in…").arg(sheet.share.hostName || qsTr("the person sharing"))
                                             : qsTr("Connecting…")
            color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
    }
    // The organization's certificate is locked: its password or PIN, for this signature only
    Text {
        objectName: "joinCertificate"
        visible: sheet.asking
        width: parent.width
        wrapMode: Text.Wrap
        text: {
            const who = sheet.share.hostName || qsTr("The person sharing")
            const from = sheet.share.certificateAuthority
            const what = sheet.share.certificateLabel
            if (sheet.askingPin)
                return from ? qsTr("%1's organization asks for your certificate from %2. Type the PIN of your card “%3” to use it.").arg(who).arg(from).arg(what)
                            : qsTr("%1's organization asks for your certificate. Type the PIN of your card “%2” to use it.").arg(who).arg(what)
            return from ? qsTr("%1's organization asks for your certificate from %2. Type the password of %3 to use it.").arg(who).arg(from).arg(what)
                        : qsTr("%1's organization asks for your certificate. Type the password of %2 to use it.").arg(who).arg(what)
        }
        color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
    }
    StyleRow {
        visible: sheet.asking
        label: sheet.askingPin ? qsTr("PIN") : qsTr("Password")
        width: parent.width
        Field {
            id: secretField
            objectName: "joinSecret"
            width: parent.width
            name: sheet.askingPin ? qsTr("PIN") : qsTr("Password")
            input.echoMode: TextInput.Password
            input.inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
            warn: sheet.share.certificateProblem !== ""
            onAccepted: if (text !== "") sheet.unlock()
        }
    }
    Text {
        objectName: "joinCertificateProblem"
        visible: sheet.asking && sheet.share.certificateProblem !== ""
        width: parent.width
        wrapMode: Text.Wrap
        text: sheet.share.certificateProblem
        color: Tokens.warnText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    Note {
        visible: sheet.asking
        text: qsTr("It signs this once and isn't kept. Without it you can still ask to join, but %1 won't see that it's you.")
                  .arg(sheet.share.hostName || qsTr("the person sharing"))
    }
    // The code the host sees too: read it out if they ask
    Row {
        objectName: "joinCode"
        visible: sheet.trying && !sheet.asking && sheet.share.waitingForHost && sheet.share.myCode !== ""
        spacing: 10
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Your code")
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        Rectangle {
            width: codeText.implicitWidth + 20; height: 30; radius: 6
            color: Tokens.codeBg
            border.color: Tokens.line
            Text {
                id: codeText
                objectName: "joinCodeText"
                anchors.centerIn: parent
                text: sheet.share.myCode
                color: Tokens.text; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                font.letterSpacing: 1
            }
        }
    }
    Note {
        visible: sheet.trying && !sheet.asking && sheet.share.waitingForHost && sheet.share.myCode !== ""
        text: qsTr("%1 sees the same code. If they ask who you are, read it to them.").arg(sheet.share.hostName || qsTr("The person sharing"))
    }
    Text {
        visible: sheet.ended
        width: parent.width
        wrapMode: Text.Wrap
        text: sheet.share.why
        color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
    }
    Note {
        visible: sheet.ended && !sheet.askedToJoin
        text: sheet.share.hasCopy ? qsTr("The board has left this computer. You may keep a copy of it as it was.")
                                  : qsTr("The board has left this computer, and yours is back.")
    }
    Rectangle { width: parent.width; height: 1; color: Tokens.line }
    Item {
        width: parent.width; height: 32
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton {
                text: sheet.ended || sheet.barred ? qsTr("OK") : qsTr("Cancel")
                primary: (sheet.ended && !sheet.share.hasCopy) || sheet.barred
                onClicked: sheet.close()
            }
            PushButton {
                visible: sheet.ended && sheet.share.hasCopy
                primary: true
                text: qsTr("Keep a Copy")
                onClicked: {
                    const path = sheet.share.keepCopy()
                    sheet.close()
                    if (path) WhiteboardApp.openBoard(path)
                }
            }
            PushButton {
                visible: sheet.ended && sheet.askedToJoin
                text: qsTr("Try Again")
                onClicked: { sheet.share.dismiss(); sheet.join() }
            }
            PushButton {
                visible: sheet.asking
                text: qsTr("Join Without It")
                onClicked: { secretField.text = ""; sheet.share.joinWithoutCertificate() }
            }
            PushButton {
                visible: sheet.asking
                primary: true
                enabled: secretField.text !== ""
                text: qsTr("Use Certificate")
                onClicked: sheet.unlock()
            }
            PushButton {
                visible: !sheet.ended && !sheet.trying && !sheet.barred
                primary: true
                enabled: sheet.share.isLink(linkField.text) && nameField.text.trim() !== ""
                text: qsTr("Join")
                onClicked: sheet.join()
            }
        }
    }

    // Three dots that take turns, while connecting and waiting
    component BusyDots: Row {
        spacing: 5
        property int lit: 0
        Timer { running: sheet.trying && sheet.visible; repeat: true; interval: 350; onTriggered: parent.lit = (parent.lit + 1) % 3 }
        Repeater {
            model: 3
            Rectangle {
                required property int index
                width: 8; height: 8; radius: 4
                color: Tokens.hi
                opacity: index === parent.lit ? 1 : 0.3
            }
        }
    }
}
