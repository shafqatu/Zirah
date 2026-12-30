import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Contacts

// A person, as on the board: a washed top card with their picture, name,
// star, job and the address books they're in, and Write, Send files and
// Invite; their numbers, addresses and dates on the left; on the right what's
// coming up with them, the certificate Mail encrypts with, their devices in
// Nearby Share, and when you last wrote to them.
Item {
    id: view
    property var card: ({})
    property var books: []
    property int version: 0
    signal command(string id)          // edit, delete, favourite, exportCard, write, sendFiles, invite (Main.qml's run)
    signal toast(string text)
    property var commands: null        // the window's CommandList (the icons' tips)
    // Main.qml's run comes back here for what the card starts itself
    function act(id) {
        if (id === "write") Qt.openUrlExternally("mailto:" + view.firstEmail)
        else if (id === "sendFiles") { if (!Contacts.launch("zirah-nearby", ["--page", "send"])) view.toast(qsTr("Nearby Share isn’t here.")) }
        else if (id === "invite") { if (!Contacts.launch("zirah-calendar", ["--new", "--with", view.firstEmail])) view.toast(qsTr("Calendar isn’t here.")) }
    }
    readonly property var t: Theme.t
    readonly property color hue: card.tint || "#0EA5E9"
    readonly property var wash: Look.heroOf(hue)
    readonly property string firstEmail: (card.emails && card.emails.length) ? card.emails[0].value : ""

    function bookOf(id) { return books.find(b => b.id === id) }
    function accountWord(b) {
        if (!b) return ""
        if (b.group === "local") return qsTr("this computer")
        const w = b.groupWords || ""
        const i = w.lastIndexOf(" · ")
        return i >= 0 ? w.substr(i + 3) : w
    }
    readonly property var chips: {
        const out = []
        const add = (id, name) => {
            const b = bookOf(id)
            out.push({ label: (b ? b.name : name) + " · " + accountWord(b), color: b ? b.color : "#64748B" })
        }
        if (card.book) add(card.book, card.bookName)
        for (const l of (card.linked || [])) add(l.book, l.bookName)
        return out
    }
    readonly property var fields: {
        const out = []
        for (const p of (card.phones || [])) out.push({ label: p.label || qsTr("phone"), value: p.value, kind: "phone" })
        for (const e of (card.emails || [])) out.push({ label: e.label || qsTr("email"), value: e.value, kind: "email" })
        if (card.birthday) {
            const days = card.birthdayIn
            out.push({ label: qsTr("birthday"), value: Look.birthdayText(card.birthday.startsWith("--") ? card.birthday : "--" + card.birthday.substr(5)),
                       hint: days === 0 ? qsTr("today") + (card.turns ? qsTr(" · turns %1").arg(card.turns) : "")
                                        : Look.inDays(days) + (card.turns && days < 60 ? qsTr(" · turns %1").arg(card.turns) : ""),
                       hot: days === 0, kind: "birthday" })
        }
        for (const a of (card.addresses || [])) out.push({ label: a.label && a.label !== "home" && a.label !== "work" ? a.label : (a.label === "home" ? qsTr("home address") : a.label === "work" ? qsTr("work address") : qsTr("address")), value: a.value, kind: "address" })
        for (const u of (card.urls || [])) out.push({ label: qsTr("web"), value: u.value, kind: "url" })
        if (card.nickname) out.push({ label: qsTr("nickname"), value: card.nickname, kind: "text" })
        if (card.note) out.push({ label: qsTr("notes"), value: card.note, kind: "note" })
        return out
    }
    readonly property var sideCards: {
        const out = []
        const first = (card.given || card.name || "").split(" ")[0]
        const c = (card.coming || [])[0]
        if (c) {
            const answered = c.myStatus && c.myStatus !== "NEEDS-ACTION"
            out.push({ head: qsTr("COMING UP"), headInk: Look.accent, title: c.summary,
                       text: Look.eventWhen(c.start * 1000, c.allDay) + (c.myStatus === "NEEDS-ACTION" ? qsTr(" · you haven’t answered") : (answered ? "" : (c.location ? " · " + c.location : ""))),
                       icon: "calendar", fx: "calendar", hue: "#E11D48", act: "calendar" })
        }
        if (card.certificateUntil) {
            const d = new Date(card.certificateUntil * 1000)
            out.push({ head: qsTr("ENCRYPTED MAIL"), headInk: Look.tone("ok").ink, title: qsTr("Certificate until %1 %2").arg(Look.monthShort[d.getMonth()]).arg(d.getFullYear()),
                       text: qsTr("From %1’s signed mail · Certificates › People").arg(first), icon: "cert", fx: "certificates", hue: "#16A34A", tone: "ok" })
        }
        for (const dev of (card.devices || []).slice(0, 1)) {
            const d = new Date(dev.linked * 1000)
            out.push({ head: qsTr("NEARBY SHARE"), headInk: Look.muted, title: dev.name,
                       text: qsTr("A device you know, since %1 %2").arg(d.getDate()).arg(Look.monthNames[d.getMonth()]), icon: "nearby", fx: "nearby", hue: "#0D9488", act: "nearby" })
        }
        if (card.lastWritten)
            out.push({ head: qsTr("LAST WRITTEN"), headInk: Look.muted, title: Look.whenWritten(card.lastWritten * 1000),
                       text: qsTr("from Mail, to %1").arg(view.firstEmail), icon: "mail", fx: "mail", hue: "#2563EB", act: "mail" })
        if (out.length === 0)
            out.push({ head: qsTr("NOTHING COMING UP"), headInk: Look.muted, title: qsTr("No meetings with %1").arg(first || qsTr("them")),
                       text: qsTr("Invitations you send or get with them show here."), icon: "calendar", fx: "", hue: "#64748B" })
        return out
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 32
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 18; y: 16
            width: flick.width - 36
            spacing: 12

            // ---- the top card
            Rectangle {
                id: hero
                width: parent.width
                height: Math.max(136, heroCol.implicitHeight + 28)
                radius: Look.heroR
                border.width: 1; border.color: view.wash.border
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: view.wash.a }
                    GradientStop { position: 1; color: view.wash.b }
                }
                Face {
                    id: bigFace
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    size: 108
                    uid: view.card.uid || ""
                    hasPhoto: view.card.hasPhoto === true
                    initials: view.card.initials || "?"
                    tint: view.hue
                    version: view.version
                    ring: !Look.mono && !Look.classic && !Look.dark
                }
                Column {
                    id: heroCol
                    anchors.left: bigFace.right; anchors.leftMargin: 16
                    anchors.right: tools.left; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Row {
                        spacing: 8
                        width: parent.width
                        Text {
                            id: nameText
                            width: Math.min(implicitWidth, parent.width - 30)
                            elide: Text.ElideRight
                            text: view.card.name || ""
                            color: Look.mono ? Look.ink : (Look.dark ? "#FFFFFF" : Theme.c.text)
                            font.family: view.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold
                        }
                        Item {
                            id: star
                            width: 20; height: 20
                            anchors.verticalCenter: nameText.verticalCenter
                            Canvas {
                                id: starCanvas
                                anchors.centerIn: parent
                                width: 17; height: 17
                                readonly property bool on: view.card.favourite === true
                                readonly property color ink: on ? Look.star : Theme.c.muted
                                onOnChanged: requestPaint()
                                onInkChanged: requestPaint()
                                onPaint: {
                                    const ctx = getContext("2d")
                                    ctx.reset()
                                    ctx.scale(width / 24, height / 24)
                                    ctx.lineJoin = "round"
                                    ctx.lineWidth = 1.7
                                    ctx.strokeStyle = ink
                                    ctx.fillStyle = ink
                                    ctx.path = Look.icons.star
                                    if (on) ctx.fill()
                                    ctx.stroke()
                                }
                            }
                            MouseArea { id: starMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: view.command("favourite") }
                            Accessible.role: Accessible.CheckBox
                            Accessible.name: qsTr("Favourite")
                            Accessible.checked: starCanvas.on
                            HoverTip { target: star; hovered: starMouse.containsMouse; text: starCanvas.on ? qsTr("Remove from favourites") : qsTr("Add to favourites") }
                        }
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        visible: text !== ""
                        text: [view.card.title, view.card.org].filter(x => !!x).join(" · ")
                        color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Flow {
                        width: parent.width
                        spacing: 6
                        topPadding: 2
                        Repeater {
                            model: view.chips
                            delegate: Rectangle {
                                required property var modelData
                                readonly property var ch: Look.chipOf(modelData.color)
                                height: 20; width: chipRow.implicitWidth + 16
                                radius: Look.pillR
                                color: ch.bg
                                border.width: Look.mono || Look.classic ? 1 : 0; border.color: ch.border
                                Row {
                                    id: chipRow
                                    anchors.centerIn: parent
                                    spacing: 5
                                    Rectangle { width: 7; height: 7; radius: Look.square ? 0 : 3.5; color: parent.parent.ch.dot; anchors.verticalCenter: parent.verticalCenter }
                                    Text { text: modelData.label; color: parent.parent.ch.ink; font.family: view.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                                }
                            }
                        }
                    }
                    // (onto a second line when the card is too narrow for the three)
                    Flow {
                        width: parent.width
                        spacing: 6
                        topPadding: 6
                        IconBtn {
                            visible: view.firstEmail !== ""
                            primary: true; icon: "mail"; text: qsTr("Write", "email"); height: 28
                            command: "write"
                            onClicked: view.command(command)
                        }
                        IconBtn {
                            icon: "nearby"; text: qsTr("Send files"); height: 28
                            command: "sendFiles"
                            onClicked: view.command(command)
                        }
                        IconBtn {
                            visible: view.firstEmail !== ""
                            icon: "calendar"; text: qsTr("Invite"); height: 28
                            command: "invite"
                            onClicked: view.command(command)
                        }
                    }
                }
                Row {
                    id: tools
                    anchors.right: parent.right; anchors.rightMargin: 10
                    anchors.top: parent.top; anchors.topMargin: 10
                    spacing: 4
                    IconBtn { icon: "pen"; tip: qsTr("Edit"); command: "edit"; commands: view.commands; enabled: view.card.readOnly !== true; onClicked: view.command(command) }
                    IconBtn { icon: "exp"; tip: qsTr("Export this card…"); command: "exportCard"; commands: view.commands; onClicked: view.command(command) }
                    IconBtn { icon: "trash"; tip: qsTr("Delete"); command: "delete"; commands: view.commands; enabled: view.card.readOnly !== true; onClicked: view.command(command) }
                }
            }

            // ---- the details and the side cards
            Row {
                width: parent.width
                spacing: 12
                Rectangle {
                    id: fieldsCard
                    width: (parent.width - 12) * 0.56
                    height: fieldsCol.implicitHeight
                    radius: Look.ir
                    color: Look.card
                    border.width: 1; border.color: Look.cardBorder
                    Column {
                        id: fieldsCol
                        width: parent.width
                        Repeater {
                            model: view.fields
                            delegate: Item {
                                id: fr
                                required property var modelData
                                required property int index
                                width: fieldsCol.width
                                height: Math.max(44, fcol.implicitHeight + 14)
                                Rectangle { visible: fr.index > 0; width: parent.width; height: 1; color: Look.line }
                                Column {
                                    id: fcol
                                    x: 12; width: parent.width - 24
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 1
                                    Text { text: fr.modelData.label; color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(10.5) }
                                    Row {
                                        width: parent.width
                                        spacing: 6
                                        Text {
                                            id: valueText
                                            width: Math.min(implicitWidth, parent.width - (hintText.visible ? hintText.implicitWidth + 6 : 0))
                                            wrapMode: fr.modelData.kind === "note" || fr.modelData.kind === "address" ? Text.Wrap : Text.NoWrap
                                            elide: Text.ElideRight
                                            maximumLineCount: 6
                                            text: fr.modelData.value
                                            color: fm.containsMouse && (fr.modelData.kind === "email" || fr.modelData.kind === "url") ? Look.accent : Theme.c.text
                                            font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                                            font.underline: fm.containsMouse && (fr.modelData.kind === "email" || fr.modelData.kind === "url")
                                        }
                                        Text {
                                            id: hintText
                                            visible: !!fr.modelData.hint
                                            anchors.baseline: valueText.baseline
                                            text: fr.modelData.hint || ""
                                            color: fr.modelData.hot ? Look.cake : Theme.c.muted
                                            font.family: view.t.font; font.pixelSize: Theme.fs(10.5)
                                        }
                                    }
                                }
                                MouseArea {
                                    id: fm
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: fr.modelData.kind === "email" || fr.modelData.kind === "url" ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: {
                                        const k = fr.modelData.kind
                                        if (k === "email") Qt.openUrlExternally("mailto:" + fr.modelData.value)
                                        else if (k === "url") Qt.openUrlExternally(/^https?:\/\//.test(fr.modelData.value) ? fr.modelData.value : "https://" + fr.modelData.value)
                                        else { Clipboard.copy(fr.modelData.value); view.toast(qsTr("Copied %1.").arg(fr.modelData.label)) }
                                    }
                                }
                                Accessible.role: Accessible.StaticText
                                Accessible.name: fr.modelData.label + ": " + fr.modelData.value
                            }
                        }
                        Item {
                            visible: view.fields.length === 0
                            width: fieldsCol.width; height: 60
                            Text {
                                anchors.centerIn: parent
                                text: qsTr("No numbers or addresses yet.")
                                color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
                            }
                        }
                    }
                }
                Column {
                    width: parent.width - 12 - fieldsCard.width
                    spacing: 8
                    Repeater {
                        model: view.sideCards
                        delegate: Rectangle {
                            id: sc
                            required property var modelData
                            readonly property var tn: modelData.tone ? Look.tone(modelData.tone) : null
                            width: parent.width
                            height: scRow.implicitHeight + 20
                            radius: Look.ir
                            color: tn ? tn.soft : Look.card
                            border.width: 1; border.color: tn ? tn.line : Look.cardBorder
                            Row {
                                id: scRow
                                x: 12; y: 10
                                width: parent.width - 24
                                spacing: 10
                                Item {
                                    width: 28; height: 28
                                    FxIcon { id: scFx; anchors.fill: parent; iconId: sc.modelData.fx || ""; size: 28; visible: available }
                                    Rectangle {
                                        visible: !scFx.available
                                        anchors.fill: parent
                                        radius: Look.square ? 0 : 7
                                        readonly property var w: Look.heroOf(sc.modelData.hue)
                                        color: Look.mono ? Look.paper : (Look.dark ? Look.rgba(sc.modelData.hue, 0.28) : w.soft)
                                        border.width: Look.mono || Look.classic ? 1 : 0; border.color: Look.cardBorder
                                        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; path: Look.icons[sc.modelData.icon]; color: Look.mono ? Look.ink : (Look.dark ? Look.mix(sc.modelData.hue, "#FFFFFF", 0.45) : parent.w.ink) }
                                    }
                                }
                                Column {
                                    width: parent.width - 38
                                    spacing: 2
                                    Text { width: parent.width; elide: Text.ElideRight; text: sc.modelData.head; color: sc.modelData.headInk; font.family: view.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.3 }
                                    Text { width: parent.width; elide: Text.ElideRight; text: sc.modelData.title; color: Theme.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                    Text { width: parent.width; wrapMode: Text.Wrap; text: sc.modelData.text; color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(10.5); lineHeight: 1.15 }
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: !!sc.modelData.act
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: {
                                    const a = sc.modelData.act
                                    if (a === "calendar") Contacts.launch("zirah-calendar", [])
                                    else if (a === "nearby") Contacts.launch("zirah-nearby", ["--page", "send"])
                                    else if (a === "mail") Qt.openUrlExternally("mailto:" + view.firstEmail)
                                }
                            }
                            Accessible.role: Accessible.StaticText
                            Accessible.name: sc.modelData.head + ": " + sc.modelData.title + ". " + sc.modelData.text
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 2 }
}
