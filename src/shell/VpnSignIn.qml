import QtQuick
import Ferrix.Ui
import Ferrix.Shell

// Signing in to a VPN (the canvas boards "VPN" and "Any VPN"): Ferrix's
// security service asks the shell (NetExtras.vpnAsk), the way iwd asks for a
// Wi-Fi password. Overlay.qml shows this card, takes the keyboard for it and
// keeps it out of screenshots while it's up. The question's kind:
//
//  vpn-signin  OpenVPN: a user name, a password, and the one-time code when
//              the server wants one ({code, again, user, kept})
//  vpn-form    what a company's gateway asks for, in its own words
//              ({fields: [{name, label, type: user|text|password|code|select,
//              choices, value, kept}], message, banner, error, web})
//  vpn-web     signing in on the company's, Google's or Microsoft's own page,
//              in the person's browser ({url, host})
//  vpn-cert    a gateway whose certificate nobody vouches for ({host, reason,
//              hash}): trusted by hand, or not
//
// What's typed stays in its fields only while the card is up: Sign in hands
// it to the service and empties them, and so does closing the card. A
// password is kept only when "Remember it" is ticked, by the service, where
// only the system reads it; a one-time code never is.
Glass {
    id: card
    kind: "menu"
    property string askId: ""
    property var question: ({})
    signal finished()
    readonly property var t: Theme.t
    readonly property string ask: question.kind || "vpn-signin"
    readonly property bool typed: ask === "vpn-signin" || ask === "vpn-form"
    readonly property bool mono: t.style === "mono"
    // What to ask for: [{name, label, type, choices, value, kept}]
    property var fields: []
    property var values: ({})
    property bool showPasswords: false
    property bool keep: false
    readonly property bool hasPassword: fields.some(f => f.type === "password")
    readonly property bool ready: fields.every(f => f.type === "select" || f.type === "text" || f.kept === true || (values[f.name] || "").length > 0)
    readonly property string trouble: question.error ? question.error : question.again === true ? qsTr("That wasn’t accepted. Try again.") : ""
    // The user names typed before, by VPN (not secret)
    property var users: ({})
    width: 460
    height: col.implicitHeight + 48
    Accessible.role: Accessible.Dialog
    Accessible.name: title.text
    Keys.onEscapePressed: cancel()

    readonly property string kindName: {
        const k = question.vpnKind || "openvpn"
        if (k === "openconnect") return ({ anyconnect: "Cisco AnyConnect", gp: "GlobalProtect", fortinet: "FortiGate", pulse: "Ivanti", f5: "F5", nc: "Juniper" })[question.proto] || "VPN"
        return ({ openvpn: "OpenVPN", ikev2: "IKEv2", l2tp: "L2TP", sstp: "SSTP" })[k] || "VPN"
    }
    function labelOf(f) {
        // The gateway's own words, when it has any ("OTP:", "Passcode")
        const own = (f.label || "").replace(/[\s:]+$/, "")
        if (f.type === "user") return qsTr("User name")
        if (f.type === "password" && (own === "" || /^password$/i.test(own))) return qsTr("Password")
        return own !== "" ? own : f.type === "code" ? qsTr("Code") : f.name
    }

    // The card comes up (Overlay.qml): the name typed last time, the focus
    // in the first empty field
    function start() {
        clear()
        const last = question.user || users[question.vpn || ""] || ""
        const v = {}
        let list = []
        if (ask === "vpn-signin") {
            list = [{ name: "user", type: "user", value: last }, { name: "password", type: "password", kept: question.kept === true }]
            if ((question.code || "") !== "") list.push({ name: "code", type: "code", label: qsTr("%1 (the server asked for one)").arg(question.code.replace(/[\s:]+$/, "")) })
        } else if (ask === "vpn-form") {
            list = question.fields || []
        }
        for (const f of list) v[f.name] = f.value || (f.type === "user" ? last : "")
        values = v
        fields = list
        Qt.callLater(focusFirst)
    }
    function focusFirst() {
        let first = null
        for (let i = 0; i < rows.count; ++i) {
            const f = rows.itemAt(i)
            if (!f || !f.input) continue
            if (!first) first = f
            if ((values[f.name] || "") === "" && !f.modelData.kept) { f.input.forceActiveFocus(); return }
        }
        if (first) first.input.forceActiveFocus()
        else card.forceActiveFocus()
    }
    // Enter: on to the next empty field, or sign in
    function next(index) {
        for (let i = index + 1; i < rows.count; ++i) {
            const f = rows.itemAt(i)
            if (f && f.input) { f.input.forceActiveFocus(); return }
        }
        signIn()
    }
    function set(name, value) {
        const v = Object.assign({}, values)
        v[name] = value
        values = v
    }
    function clear() {
        fields = []
        values = {}
        showPasswords = false
        keep = false
    }
    function signIn() {
        if (!typed || !ready) return
        const name = fields.find(f => f.type === "user")
        if (name) {
            const u = Object.assign({}, users)
            u[question.vpn || ""] = values[name.name]
            users = u
        }
        NetExtras.answerVpn(askId, ask === "vpn-signin" ? { user: values.user, password: values.password, code: values.code || "", keep: keep } : { fields: values, keep: keep })
        clear()
        finished()
    }
    // The page opens in the person's browser and this card gets out of its
    // way; the VPN goes on by itself once they've signed in there
    function openPage() {
        NetExtras.openVpnPage(askId, question.url || "")
        clear()
        finished()
    }
    function onThePage() {
        NetExtras.answerVpn(askId, { web: true })
        clear()
        finished()
    }
    function trust() {
        NetExtras.answerVpn(askId, { trust: true })
        clear()
        finished()
    }
    function cancel() {
        NetExtras.answerVpn(askId, { cancel: true })
        clear()
        finished()
    }

    component Label: Text { width: parent.width; elide: Text.ElideRight; color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
    component Words: Text { width: parent.width; wrapMode: Text.Wrap; color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12.5) }

    Column {
        id: col
        x: 24; y: 24
        width: parent.width - 48
        spacing: 14
        Row {
            width: parent.width
            spacing: 14
            Rectangle {
                width: 46; height: 46
                radius: card.t.popRadius > 0 ? 11 : 0
                color: Qt.alpha(card.ask === "vpn-cert" ? card.t.danger : card.t.accent, card.mono ? 0 : 0.12)
                border.width: card.mono ? 1 : 0; border.color: card.t.text
                PathIcon { anchors.centerIn: parent; size: 26; color: card.mono ? card.t.text : card.ask === "vpn-cert" ? card.t.danger : card.t.accent
                           path: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z " + (card.ask === "vpn-cert" ? "M12 8.5v4.2 M12 15.6v.01" : "M10 11.5V10a2 2 0 0 1 4 0v1.5 M9 11.5h6v4H9z") }
            }
            Column {
                width: parent.width - 60
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    id: title
                    width: parent.width; elide: Text.ElideRight
                    text: card.ask === "vpn-cert" ? qsTr("Is this really %1?").arg(card.question.host || card.question.server || "")
                                                  : qsTr("%1 asks you to sign in").arg(card.question.name || qsTr("The VPN"))
                    color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: card.kindName + (card.question.server ? " · " + card.question.server : "")
                    color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }

        // ---- On a page of its own, in the browser ----
        Column {
            visible: card.ask === "vpn-web"
            width: parent.width
            spacing: 12
            Text {
                visible: card.trouble !== ""
                width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: card.trouble
                color: card.t.danger; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Words {
                text: qsTr("It signs people in on a web page. The page opens in your browser, where you may be signed in to Google, Microsoft or your company already; the VPN connects by itself once you’re done there.")
            }
            Rectangle {
                width: parent.width; height: 40
                radius: Math.min(card.t.pRadius, 8)
                color: Qt.alpha(card.t.text, card.mono ? 0 : 0.05)
                border.width: 1; border.color: Qt.alpha(card.t.text, card.mono ? 1 : 0.12)
                PathIcon { id: lock; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 15; color: card.t.muted; path: "M8 11V8a4 4 0 0 1 8 0v3 M6 11h12v9H6z" }
                Text {
                    x: 36; width: parent.width - 48; elide: Text.ElideMiddle
                    anchors.verticalCenter: parent.verticalCenter
                    text: card.question.host || card.question.server || ""
                    color: card.t.text; font.family: "monospace"; font.pixelSize: Theme.fs(12.5)
                }
            }
            Words { text: qsTr("Ferrix never sees your password there.") }
        }

        // ---- A certificate nobody vouches for ----
        Column {
            visible: card.ask === "vpn-cert"
            width: parent.width
            spacing: 10
            Words { text: qsTr("Nothing vouches for this server’s certificate, so someone on the way could be pretending to be it. Trust it only if your company told you to expect this, or gave you the fingerprint below.") }
            Words { visible: text !== ""; text: card.question.reason || "" }
            Label { text: qsTr("Fingerprint") }
            Text { width: parent.width; wrapMode: Text.WrapAnywhere; text: card.question.hash || ""
                   color: card.t.text; font.family: "monospace"; font.pixelSize: Theme.fs(11.5) }
        }

        // ---- Typed ----
        // The gateway's own words first, then why the last try failed
        Words { visible: card.ask === "vpn-form" && text !== ""; maximumLineCount: 8; elide: Text.ElideRight; textFormat: Text.PlainText
                text: [card.question.banner || "", card.question.message || ""].filter((x, i, a) => x !== "" && a.indexOf(x) === i).join("\n") }
        Text {
            visible: card.typed && card.trouble !== ""
            width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
            text: card.trouble
            color: card.t.danger; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
        Repeater {
            id: rows
            model: card.fields
            delegate: Column {
                id: row
                required property var modelData
                required property int index
                readonly property string name: modelData.name
                readonly property bool password: modelData.type === "password"
                readonly property bool select: modelData.type === "select"
                readonly property var input: select ? null : field.input
                width: col.width
                spacing: 5
                Label { text: card.labelOf(row.modelData) }
                Row {
                    visible: !row.select
                    width: parent.width
                    spacing: 8
                    Field {
                        id: field
                        width: parent.width - (row.password ? showButton.width + 8 : 0)
                        name: card.labelOf(row.modelData)
                        mono: row.modelData.type === "code"
                        warn: row.password && card.trouble !== "" && text === ""
                        placeholder: row.modelData.kept ? qsTr("The one you kept") : ""
                        input.echoMode: row.password && !card.showPasswords ? TextInput.Password : TextInput.Normal
                        // (Ferrix.Ui's fields don't take Tab by themselves: these do, in order)
                        input.activeFocusOnTab: true
                        Component.onCompleted: text = card.values[row.name] || ""
                        onTextChanged: if (!row.select && card.values[row.name] !== text) card.set(row.name, text)
                        onAccepted: card.next(row.index)
                    }
                    PushButton { id: showButton; visible: row.password; fontSize: 12; text: card.showPasswords ? qsTr("Hide") : qsTr("Show"); onClicked: card.showPasswords = !card.showPasswords }
                }
                // A choice (the group, at many companies): all of them to see
                Flickable {
                    visible: row.select
                    width: parent.width
                    height: Math.min(contentHeight, 150)
                    contentHeight: choices.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    Flow {
                        id: choices
                        width: parent.width
                        spacing: 6
                        Repeater {
                            model: row.select ? (row.modelData.choices || []) : []
                            delegate: Rectangle {
                                id: choice
                                required property var modelData
                                readonly property bool on: card.values[row.name] === modelData.value
                                width: Math.min(choices.width, choiceText.implicitWidth + 24); height: 30
                                radius: Math.min(card.t.pRadius, 8)
                                color: on ? (card.mono ? card.t.text : Qt.alpha(card.t.accent, 0.16)) : choiceArea.containsMouse ? Qt.alpha(card.t.text, 0.07) : "transparent"
                                border.width: 1; border.color: on ? (card.mono ? card.t.text : card.t.accent) : Qt.alpha(card.t.text, card.mono ? 1 : 0.18)
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: modelData.label
                                Accessible.checked: on
                                activeFocusOnTab: true
                                Keys.onSpacePressed: card.set(row.name, modelData.value)
                                Text { id: choiceText; anchors.centerIn: parent; width: Math.min(implicitWidth, parent.width - 20); elide: Text.ElideRight; textFormat: Text.PlainText
                                       text: choice.modelData.label; color: choice.on && card.mono ? "#FFFFFF" : card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: choice.on ? Font.DemiBold : Font.Normal }
                                MouseArea { id: choiceArea; anchors.fill: parent; hoverEnabled: true; onClicked: card.set(row.name, choice.modelData.value) }
                            }
                        }
                    }
                }
            }
        }
        Item {
            visible: card.typed && card.hasPassword
            width: parent.width
            height: Math.max(keepSwitch.height, keepWords.implicitHeight)
            FSwitch { id: keepSwitch; anchors.verticalCenter: parent.verticalCenter; checked: card.keep; onToggled: on => card.keep = on
                      activeFocusOnTab: true; Accessible.name: keepWords.text }
            Text {
                id: keepWords
                x: keepSwitch.width + 10
                width: parent.width - x
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.Wrap
                text: qsTr("Remember it on this computer, where only the system can read it")
                color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
                MouseArea { anchors.fill: parent; onClicked: card.keep = !card.keep }
            }
        }
        // Buttons: the way on is on the right
        Item {
            width: parent.width
            height: acts.height
            PushButton { visible: card.ask === "vpn-form" && card.question.web === true; text: qsTr("On its web page…"); onClicked: card.onThePage() }
            Row {
                id: acts
                anchors.right: parent.right
                spacing: 8
                PushButton { text: card.ask === "vpn-cert" ? qsTr("Don’t connect") : qsTr("Cancel"); primary: card.ask === "vpn-cert"; onClicked: card.cancel() }
                PushButton { visible: card.ask === "vpn-cert"; text: qsTr("Trust it"); onClicked: card.trust() }
                PushButton { visible: card.typed; primary: true; enabled: card.ready; text: qsTr("Sign in"); onClicked: card.signIn() }
                PushButton { visible: card.ask === "vpn-web"; primary: true; text: qsTr("Open the page"); onClicked: card.openPage() }
            }
        }
    }
}
