import QtQuick
import Zirah.Ui
import Zirah.Phone
import "Glyphs.js" as G

// Messages (canvas board PhoneMessages): the conversations on the left, the
// one open on the right, a reply under it. An Android phone has them all
// (fetched when opened); an iPhone only what came while it was linked and near.
Item {
    id: page
    readonly property var win: Window.window
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ph: Phone.phone
    readonly property bool iphone: ph.kind === "iphone"
    readonly property bool textsOn: !ph.shares || ph.shares.texts !== false
    readonly property bool gone: iphone && !(ph.iphone && ph.iphone.map)
    property string query: ""
    // (Edit › Search Messages and Phone › Send, from the window's list)
    function focusSearch() { searchInput.forceActiveFocus() }
    readonly property bool canSend: convo.visible && composer.can && edit.text.trim() !== ""
    function sendNow() { composer.go() }
    readonly property var shown: Phone.threads.filter(th => {
        if (query === "") return true
        const q = query.toLowerCase()
        return th.people.some(p => (p.name || "").toLowerCase().includes(q) || (p.number || "").includes(q)) || (th.last.body || "").toLowerCase().includes(q)
    })

    // ---- the conversations
    Item {
        id: listSide
        width: Math.min(320, parent.width * 0.36)
        height: parent.height
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: page.c.divider }

        Rectangle {
            id: search
            x: 12; y: 12; width: parent.width - 24 - newButton.width - 8; height: 32
            radius: page.c.fieldRadius; color: page.c.fieldBg; border.width: 1; border.color: page.c.fieldBorder
            PathIcon { x: 9; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: G.search; color: page.c.muted }
            TextInput {
                id: searchInput
                x: 30; width: parent.width - 38; anchors.verticalCenter: parent.verticalCenter
                color: page.c.fieldText; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); clip: true
                selectByMouse: true
                onTextChanged: page.query = text
                Accessible.role: Accessible.EditableText
                Accessible.name: qsTr("Search messages")
                Text { visible: !parent.text; text: qsTr("Search messages"); color: page.c.muted; font: parent.font }
            }
        }
        Rectangle {
            id: newButton
            anchors.right: parent.right; anchors.rightMargin: 12; y: 12
            width: 32; height: 32; radius: page.c.fieldRadius
            color: newMouse.containsMouse ? page.c.hover : "transparent"; border.width: 1; border.color: page.c.fieldBorder
            PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2.2; path: G.plus; color: page.c.text }
            readonly property string command: "newMessage"
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("New message")
            MouseArea { id: newMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Phone.sheet = "new" }
            HoverTip { target: newButton; hovered: newMouse.containsMouse; command: newButton.command; text: newButton.Accessible.name }
        }

        // An iPhone: only from now on
        Rectangle {
            id: since
            visible: page.iphone
            x: 12; y: search.y + search.height + 10; width: parent.width - 24
            height: visible ? sinceCol.implicitHeight + 16 : 0
            radius: page.c.square ? 0 : 8
            color: page.win.soft("accent", 0.1); border.width: 1; border.color: page.win.soft("accent", 0.35)
            Column {
                id: sinceCol
                x: 10; y: 8; width: parent.width - 20; spacing: 2
                Text { text: qsTr("Since you linked at %1").arg(Qt.formatTime(new Date((page.ph.linkedAt || 0) * 1000), "hh:mm")); color: page.win.tone("accent")
                       font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                       text: qsTr("Texts and iMessages that arrive while the iPhone is near show here. Older ones stay on the iPhone.") }
            }
        }

        ListView {
            id: threadList
            x: 6; y: (since.visible ? since.y + since.height : search.y + search.height) + 8
            width: parent.width - 12; height: parent.height - y - 6
            clip: true
            spacing: 2
            model: page.shown
            boundsBehavior: Flickable.StopAtBounds
            delegate: Rectangle {
                id: trow
                required property var modelData
                readonly property var th: modelData
                readonly property bool on: th.id === Phone.threadId
                readonly property string title: th.people.map(p => page.win.personName(p)).join(", ")
                width: threadList.width; height: 58
                radius: page.c.itemRadius
                color: on ? (page.c.selBg !== "" ? page.c.selBg : page.win.soft("accent", 0.14)) : tmouse.containsMouse ? page.c.hover : "transparent"
                Rectangle {
                    id: av
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    width: 34; height: 34; radius: page.c.square ? 0 : 17
                    color: page.win.mono ? "transparent" : page.win.hue(trow.title); border.width: page.win.mono ? 1 : 0; border.color: page.c.text
                    Text { anchors.centerIn: parent; text: trow.th.group ? trow.title[0] || "#" : page.win.initials(trow.title)
                           color: page.win.mono ? page.c.text : "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                }
                Column {
                    anchors.left: av.right; anchors.leftMargin: 10; anchors.right: parent.right; anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Item {
                        width: parent.width; height: nameText.implicitHeight
                        Row {
                            spacing: 6
                            width: parent.width - timeText.width - 6
                            Text { id: nameText; width: Math.min(implicitWidth, parent.width - (tag.visible ? tag.width + 6 : 0)); elide: Text.ElideRight
                                   text: trow.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                                   font.weight: trow.th.unread > 0 ? Font.Bold : Font.DemiBold }
                            Rectangle {
                                id: tag
                                visible: !!trow.th.group || !!(page.iphone && trow.th.last && trow.th.last.kind)
                                anchors.verticalCenter: parent.verticalCenter
                                width: tagText.implicitWidth + 10; height: 15; radius: page.c.square ? 0 : 7
                                color: page.win.soft(trow.th.group ? "warn" : "accent", 0.18)
                                border.width: page.win.mono ? 1 : 0; border.color: page.c.text
                                Text { id: tagText; anchors.centerIn: parent; text: trow.th.group ? qsTr("Group") : qsTr("iMessage")
                                       color: page.win.tone(trow.th.group ? "warn" : "accent"); font.family: page.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.DemiBold }
                            }
                        }
                        Text { id: timeText; anchors.right: parent.right; text: page.win.when(trow.th.last.date); color: page.c.muted
                               font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                    Item {
                        width: parent.width; height: preview.implicitHeight
                        Text {
                            id: preview
                            width: parent.width - 14; elide: Text.ElideRight; maximumLineCount: 1
                            textFormat: Text.PlainText
                            text: (trow.th.last.out ? qsTr("You: ") : "") + (trow.th.last.pictures > 0 && !trow.th.last.body ? qsTr("Picture") : (trow.th.last.body || "").replace(/\n/g, " "))
                            color: trow.th.unread > 0 ? page.c.text : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                        Rectangle { visible: trow.th.unread > 0; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                    width: 8; height: 8; radius: 4; color: page.win.fill("accent") }
                    }
                }
                Accessible.role: Accessible.Button
                Accessible.name: title + ": " + (th.last.body || "")
                MouseArea { id: tmouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Phone.openThread(trow.th.id) }
            }
            ScrollBar { flickable: threadList; anchors.right: parent.right; height: parent.height }
        }
        // Nothing yet
        Column {
            visible: page.shown.length === 0
            anchors.centerIn: threadList
            width: threadList.width - 40; spacing: 6
            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 30; lineWidth: 1.8; path: G.message; color: page.c.muted }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color: page.c.muted
                font.family: page.t.font; font.pixelSize: Theme.fs(12)
                text: !page.textsOn ? qsTr("Texts are off for this phone. This phone › What it shares turns them on.")
                    : page.query !== "" ? qsTr("Nothing matches “%1”.").arg(page.query)
                    : page.iphone ? qsTr("Texts that arrive from now on show here.")
                    : page.ph.here ? qsTr("Asking the phone for its conversations…") : qsTr("The phone isn’t here. Its texts show once it’s on the same Wi-Fi.")
            }
        }
    }

    // ---- the conversation
    Item {
        id: convo
        x: listSide.width; width: parent.width - x; height: parent.height
        readonly property var th: Phone.thread
        readonly property var people: th.people || []
        readonly property string title: people.map(p => page.win.personName(p)).join(", ")
        visible: Phone.threadId !== "" && th.id !== undefined

        // Header
        Item {
            id: head
            width: parent.width; height: 58
            Rectangle {
                id: hav
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 34; height: 34; radius: page.c.square ? 0 : 17
                color: page.win.mono ? "transparent" : page.win.hue(convo.title); border.width: page.win.mono ? 1 : 0; border.color: page.c.text
                Text { anchors.centerIn: parent; text: convo.th.group ? (convo.title[0] || "#") : page.win.initials(convo.title)
                       color: page.win.mono ? page.c.text : "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            }
            Column {
                anchors.left: hav.right; anchors.leftMargin: 10; anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                Text { width: parent.width; elide: Text.ElideRight; text: convo.title; color: page.c.text
                       font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; elide: Text.ElideRight; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                    text: page.iphone
                          ? (page.gone ? qsTr("%1 is out of reach").arg(page.ph.name) : qsTr("Through %1 over Bluetooth").arg(page.ph.name))
                          : convo.th.group ? qsTr("%1 and you · group text (MMS)").arg(convo.people.map(p => page.win.personName(p)).join(", "))
                          : qsTr("%1 · texts through %2").arg(convo.people.length ? convo.people[0].number : "").arg(page.ph.name)
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
        }

        // Out of reach: an iPhone that walked away
        Rectangle {
            id: away
            visible: page.gone && page.ph.iphone && page.ph.iphone.gone
            x: 16; y: head.height + 10; width: parent.width - 32
            height: visible ? awayCol.implicitHeight + 18 : 0
            radius: page.c.square ? 0 : 9
            color: page.win.soft("warn"); border.width: 1; border.color: page.win.soft("warn", 0.5)
            PathIcon { x: 12; y: 11; size: 16; lineWidth: 2; path: G.warn; color: page.win.tone("warn") }
            Column {
                id: awayCol
                x: 38; y: 9; width: parent.width - 50; spacing: 2
                Text { text: qsTr("%1 is out of reach").arg(page.ph.name); color: page.win.tone("warn"); font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                       text: qsTr("Since %1. While it’s away nothing new arrives here, and Apple’s message access gives a computer only what arrives while linked, so texts that come meanwhile won’t show here later.")
                             .arg(Qt.formatTime(new Date((page.ph.iphone && page.ph.iphone.gone) || 0), "hh:mm")) }
            }
        }

        readonly property var rows: {
            const out = []
            const msgs = th.messages || []
            if (page.iphone) out.push({ kind: "linked", label: qsTr("Linked at %1: earlier messages stay on the iPhone").arg(Qt.formatTime(new Date((page.ph.linkedAt || 0) * 1000), "hh:mm")) })
            else if (msgs.length && th.olderGone) out.push({ kind: "linked", label: qsTr("Older messages here were let go after 30 days; the phone still has them") })
            let lastDay = ""
            for (let i = 0; i < msgs.length; ++i) {
                const m = msgs[i]
                const d = new Date(m.date)
                const day = d.toDateString()
                if (day !== lastDay) {
                    const today = new Date(page.win.now)
                    out.push({ kind: "day", label: day === today.toDateString() ? qsTr("Today") : (page.win.now - m.date < 6 * 86400000 ? Qt.formatDate(d, "dddd") : Qt.formatDate(d, "d MMMM yyyy")) })
                    lastDay = day
                }
                const next = msgs[i + 1], prev = msgs[i - 1]
                const lastOfRun = !next || next.out !== m.out || next.from !== m.from || next.date - m.date > 600000
                const firstOfRun = !prev || prev.out !== m.out || prev.from !== m.from || new Date(prev.date).toDateString() !== day
                out.push({ kind: "msg", m: m, last: lastOfRun, first: firstOfRun, group: !!th.group })
            }
            if (page.gone && page.ph.iphone && page.ph.iphone.gone)
                out.push({ kind: "gap", label: qsTr("%1 → now: the iPhone is away; anything sent meanwhile won’t show here").arg(Qt.formatTime(new Date(page.ph.iphone.gone), "hh:mm")) })
            return out
        }
        ListView {
            id: msgList
            x: 0; y: head.height + (away.visible ? away.height + 14 : 0)
            width: parent.width; height: composer.y - y
            clip: true
            spacing: 3
            model: convo.rows
            boundsBehavior: Flickable.StopAtBounds
            header: Item {
                width: msgList.width; height: !page.iphone && (convo.th.messages || []).length >= 40 ? 36 : 10
                Text {
                    visible: parent.height > 10
                    anchors.centerIn: parent; text: qsTr("Older messages")
                    color: page.win.tone("accent"); font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Phone.older() }
                }
            }
            footer: Item { width: 1; height: 10 }
            onCountChanged: Qt.callLater(positionViewAtEnd)
            delegate: Item {
                id: d
                required property var modelData
                width: msgList.width
                height: modelData.kind === "msg" ? b.height : s.height
                MsgSep { id: s; visible: d.modelData.kind !== "msg"; row: d.modelData.kind !== "msg" ? d.modelData : ({ label: "" }) }
                MsgBubble { id: b; visible: d.modelData.kind === "msg"; row: d.modelData.kind === "msg" ? d.modelData : ({ m: {} }) }
            }
            ScrollBar { flickable: msgList; anchors.right: parent.right; height: parent.height }
        }
    }
    component MsgSep: Item {
                property var row: ({})
                width: msgList.width; height: label.implicitHeight + 16
                Text {
                    id: label
                    anchors.centerIn: parent; width: Math.min(implicitWidth, parent.width - 40); horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: row.label
                    color: row.kind === "gap" ? page.win.tone("warn") : page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(row.kind === "day" ? 11 : 10.5); font.weight: row.kind === "day" ? Font.DemiBold : Font.Normal
                }
    }
    component MsgBubble: Item {
                property var row: ({ m: {} })
                readonly property var m: row.m || ({})
                readonly property bool out: !!m.out
                readonly property bool showName: !!row.group && !out && !!row.first
                width: msgList.width
                height: col.implicitHeight + (row.last ? 8 : 0)
                Column {
                    id: col
                    x: bubbleOut ? parent.width - width - 18 : 18
                    readonly property bool bubbleOut: parent.out
                    width: Math.min(parent.width * 0.68, Math.max(body.implicitWidth, pics.width, nameLine.implicitWidth) + 24)
                    spacing: 3
                    Text { id: nameLine; visible: parent.parent.showName; text: m.fromName || m.from || ""
                           color: page.win.hue(m.fromName || m.from || ""); font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                    Rectangle {
                        width: parent.width; height: inner.implicitHeight + 14
                        radius: page.c.square ? 0 : 13
                        color: col.bubbleOut ? (page.win.mono ? "#000000" : page.c.accent) : (page.win.dark ? Qt.rgba(1, 1, 1, 0.09) : page.win.mono ? "#FFFFFF" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06))
                        border.width: page.win.mono && !col.bubbleOut ? 1 : 0; border.color: page.c.text
                        opacity: m.status === "sending" ? 0.7 : 1
                        Column {
                            id: inner
                            x: 12; y: 7; width: parent.width - 24; spacing: 6
                            Column {
                                id: pics
                                visible: (m.parts || []).length > 0
                                spacing: 4
                                width: visible ? 200 : 0
                                Repeater {
                                    model: m.parts || []
                                    Rectangle {
                                        required property var modelData
                                        readonly property string src: Phone.pictures[modelData.key] || ""
                                        width: 200; height: img.status === Image.Ready ? Math.min(220, 200 * img.implicitHeight / Math.max(1, img.implicitWidth)) : 120
                                        radius: page.c.square ? 0 : 8; clip: true
                                        color: Qt.alpha(page.c.text, 0.08)
                                        Image { id: img; anchors.fill: parent; source: parent.src; fillMode: Image.PreserveAspectCrop; asynchronous: true }
                                        Column {
                                            visible: img.status !== Image.Ready
                                            anchors.centerIn: parent; spacing: 4
                                            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 22; lineWidth: 1.8; path: G.picture; color: page.c.muted }
                                            Text { text: modelData.mime.startsWith("image") ? qsTr("Picture · asking the phone") : qsTr("Attachment · on the phone")
                                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                                        }
                                        Component.onCompleted: if (modelData.mime.startsWith("image")) Phone.picture(modelData.key)
                                    }
                                }
                            }
                            Text {
                                id: body
                                visible: (m.body || "") !== ""
                                width: Math.min(implicitWidth, msgList.width * 0.68 - 24)
                                wrapMode: Text.Wrap; textFormat: Text.PlainText
                                text: m.body || ""
                                color: col.bubbleOut ? (page.win.mono ? "#FFFFFF" : page.c.onAccent || "#FFFFFF") : page.c.text
                                font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                            }
                        }
                    }
                    Text {
                        visible: !!row.last
                        x: col.bubbleOut ? parent.width - width : 0
                        text: m.status === "sending" ? qsTr("Sending…")
                            : m.status === "failed" ? qsTr("Not sent")
                            : col.bubbleOut ? qsTr("Sent %1").arg(Qt.formatTime(new Date(m.date), "hh:mm"))
                            : Qt.formatTime(new Date(m.date), "hh:mm")
                        color: m.status === "failed" ? page.win.tone("bad") : page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(10)
                    }
                }
    }
    Item {
        id: convoRest
        x: convo.x; width: convo.width; height: convo.height
        visible: convo.visible

        // The reply
        Item {
            id: composer
            width: parent.width; height: box.height + 40
            y: parent.height - height
            readonly property bool can: !!(page.textsOn && !page.gone && (page.iphone || page.ph.here))
            Rectangle { width: parent.width; height: 1; color: page.c.divider }
            Rectangle {
                id: box
                x: 16; y: 10; width: parent.width - 32 - sendButton.width - 10
                height: Math.min(110, Math.max(34, edit.contentHeight + 16))
                radius: page.c.square ? 0 : 17
                color: page.c.fieldBg; border.width: edit.activeFocus ? 2 : 1; border.color: edit.activeFocus ? page.c.accent : page.c.fieldBorder
                opacity: composer.can ? 1 : 0.6
                Flickable {
                    x: 14; y: 8; width: parent.width - 28; height: parent.height - 16
                    contentHeight: edit.contentHeight; clip: true
                    TextEdit {
                        id: edit
                        width: parent.width; wrapMode: TextEdit.Wrap; enabled: composer.can
                        color: page.c.fieldText; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                        selectByMouse: true
                        Accessible.role: Accessible.EditableText
                        Accessible.name: qsTr("Text message")
                        Keys.onReturnPressed: (e) => { if (e.modifiers & Qt.ShiftModifier) e.accepted = false; else composer.go() }
                        Text {
                            visible: !edit.text
                            text: page.gone ? qsTr("Write when the iPhone is back") : !page.textsOn ? qsTr("Texts are off for this phone")
                                : !page.iphone && !page.ph.here ? qsTr("The phone isn’t here") : convo.th.group ? qsTr("Text the group (MMS)") : qsTr("Text message")
                            color: page.c.muted; font: edit.font
                        }
                        SpellCheck { field: "phone/message"; place: qsTr("Phone’s messages"); app: "Phone" }
                    }
                }
            }
            function go() {
                const text = edit.text.trim()
                if (!text || !can) return
                Phone.send(text)
                edit.text = ""
            }
            Rectangle {
                id: sendButton
                anchors.left: box.right; anchors.leftMargin: 10; anchors.bottom: box.bottom
                width: 34; height: 34; radius: page.c.square ? 0 : 17
                color: composer.can && edit.text.trim() ? page.c.accent : Qt.alpha(page.c.accent, 0.4)
                PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2.2; path: G.send; color: page.win.mono ? "#FFFFFF" : (page.c.onAccent || "#FFFFFF") }
                readonly property string command: "send"
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Send")
                MouseArea { id: sendMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: composer.go() }
                HoverTip { target: sendButton; hovered: sendMouse.containsMouse; command: sendButton.command; text: sendButton.Accessible.name }
            }
            Text {
                x: 18; y: box.y + box.height + 6; width: parent.width - 100; elide: Text.ElideRight
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10)
                text: page.gone ? qsTr("Waiting for %1 · nothing is queued here").arg(page.ph.name)
                    : page.iphone ? qsTr("Through %1: it sends iMessage or a text, as it would itself").arg(page.ph.name)
                    : convo.th.group ? qsTr("MMS to %n people · sent by %1", "", convo.people.length).arg(page.ph.name)
                    : qsTr("SMS · sent by %1 from its SIM").arg(page.ph.name)
            }
            Text {
                visible: !page.iphone
                anchors.right: parent.right; anchors.rightMargin: 60; y: box.y + box.height + 6
                text: edit.text.length + "/" + (edit.text.length <= 160 ? 160 : Math.ceil(edit.text.length / 153) * 153)
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10)
            }
        }
    }
    // Nothing open
    Column {
        visible: !convo.visible
        x: listSide.width + (parent.width - listSide.width - width) / 2; anchors.verticalCenter: parent.verticalCenter
        width: 300; spacing: 8
        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 40; lineWidth: 1.6; path: G.message; color: page.c.muted }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color: page.c.muted
               font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
               text: qsTr("Pick a conversation, or start a new one with the + button (Ctrl+N).") }
    }
}
