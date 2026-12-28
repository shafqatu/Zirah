import QtQuick
import Zirah.Ui
import Zirah.Chat

// One line of a chat, as on the board ChatMain: a day between days, a note
// from the core (centred, quiet), or a message: yours on the right in the
// theme's accent, theirs on the left; in a group with the sender's face and
// name. Quotes, pictures, files, reactions, "edited" and the ticks (sent,
// delivered, read; a clock while it waits; a red mark when it failed).
Item {
    id: line
    required property var item
    required property var store
    property bool group: false
    property real maxBubble: 440
    signal menu(var msg, real x, real y)
    signal showPicture(var msg)
    signal goTo(int msgId)
    readonly property var t: Theme.t
    readonly property var msg: item.kind === "message" ? (store.msgs[item.msg_id] || null) : null
    readonly property bool day: item.kind === "dayMarker"
    readonly property bool info: !!msg && (msg.isInfo || msg.fromId === store.infoId)
    readonly property bool mine: !!msg && msg.fromId === store.selfId && !info
    readonly property bool picture: !!msg && ["Image", "Gif", "Sticker"].indexOf(msg.viewType) >= 0 && !!msg.file
    readonly property bool hasFile: !!msg && !!msg.file && !picture
    readonly property bool showFace: group && !mine && !info
    readonly property color ink: mine ? Look.mineInk : Theme.c.text
    readonly property color sub: mine ? Look.mineMuted : Theme.c.muted
    width: ListView.view ? ListView.view.width : 400
    height: day ? 34 : info ? noteBox.height + 10 : msg ? body.height + (reactRow.visible ? 14 : 0) + 6 : 0
    Accessible.role: Accessible.StaticText
    Accessible.name: day ? dayText.text : !msg ? "" : (mine ? qsTr("You") : senderName()) + ": " + (msg.text || msg.fileName || "") + ", " + Chat.when(msg.timestamp, false)

    function senderName() {
        if (!msg) return ""
        return msg.overrideSenderName || (msg.sender ? msg.sender.displayName : "")
    }
    // Plain text with its links made clickable (and nothing else read as markup)
    function linked(s) {
        const esc = String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;")
        const col = mine ? "#FFFFFF" : String(Look.mono ? Look.ink : Theme.c.accent)
        return esc.replace(/(https?:\/\/[^\s<]+[^\s<.,;:!?)\]'"])/g, '<a href="$1" style="color:' + col + '">$1</a>').replace(/\n/g, "<br>")
    }

    // ---- A day ----
    Rectangle {
        visible: line.day
        anchors.centerIn: parent
        width: dayText.implicitWidth + 20; height: 22; radius: Look.pillR
        color: Look.dayBg
        Text { id: dayText; anchors.centerIn: parent; text: line.day ? Chat.dayLabel(line.item.timestamp) : ""; color: Theme.c.muted; font.family: line.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
    }

    // ---- A note from the core (someone joined, encryption, a group renamed) ----
    Rectangle {
        id: noteBox
        visible: line.info
        anchors.horizontalCenter: parent.horizontalCenter
        y: 5
        width: Math.min(520, parent.width - 40, noteText.implicitWidth + 44)
        height: noteText.height + 14
        radius: Look.ir
        color: Look.noteBg
        border.width: 1; border.color: Look.noteLine
        PathIcon { id: noteIcon; x: 12; y: 8; path: Look.icons.lock; size: 14; lineWidth: 2.2; color: Look.okInk }
        Text {
            id: noteText
            anchors.left: noteIcon.right; anchors.leftMargin: 8
            y: 7
            width: Math.min(implicitWidth, 520 - 44, line.width - 84)
            text: line.info ? line.msg.text : ""
            wrapMode: Text.Wrap
            color: Theme.c.muted; font.family: line.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
        }
    }

    // ---- A message ----
    Item {
        id: body
        visible: !!line.msg && !line.info
        width: parent.width
        height: Math.max(bubble.height + (nameText.visible ? nameText.height + 2 : 0), line.showFace ? 30 : 0)
        Face {
            id: face
            visible: line.showFace
            x: 18; anchors.bottom: parent.bottom
            size: 28
            name: line.senderName()
            picture: line.msg && line.msg.sender ? (line.msg.sender.profileImage || "") : ""
            tint: line.msg && line.msg.sender ? line.msg.sender.color : ""
        }
        Text {
            id: nameText
            visible: line.showFace
            x: bubble.x + 10
            text: line.senderName()
            color: Look.mono ? Look.ink : (line.msg && line.msg.sender ? Look.mix(line.msg.sender.color || "#64748B", Look.dark ? "#FFFFFF" : "#000000", 0.2) : Theme.c.muted)
            font.family: line.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold
        }
        Rectangle {
            id: bubble
            readonly property real inner: Math.min(line.maxBubble, line.width * 0.72) - 24
            x: line.mine ? parent.width - width - 18 : (line.showFace ? face.x + face.width + 8 : 18)
            anchors.bottom: parent.bottom
            width: Math.max(stack.width + 24, metaRow.width + 24, line.picture ? 0 : 60)
            height: stack.height + 14
            radius: Look.bR
            gradient: Gradient {
                GradientStop { position: 0; color: line.mine ? Look.mineBg2 : Look.theirsBg }
                GradientStop { position: 1; color: line.mine ? Look.mineBg : Look.theirsBg }
            }
            border.width: line.mine ? (Look.mono ? 1.5 : 0) : 1
            border.color: line.mine ? Look.mineLine : Look.theirsLine

            Column {
                id: stack
                x: 12; y: 8
                spacing: 4
                width: Math.max(quoteBox.visible ? quoteBox.width : 0, pic.visible ? pic.width : 0, fileBox.visible ? fileBox.width : 0,
                                textItem.visible ? textItem.width : 0, metaRow.width)
                // What it answers
                Rectangle {
                    id: quoteBox
                    visible: !!line.msg && !!line.msg.quote
                    width: Math.min(bubble.inner, Math.max(quoteName.implicitWidth, quoteText.implicitWidth) + 16)
                    height: quoteCol.height + 8
                    radius: Look.square ? 0 : 6
                    color: line.mine ? Qt.rgba(1, 1, 1, 0.16) : Look.dayBg
                    Rectangle { width: 3; height: parent.height; color: line.mine ? "#FFFFFF" : Look.quoteBar; radius: Look.square ? 0 : 1.5 }
                    Column {
                        id: quoteCol
                        x: 10; y: 4
                        width: parent.width - 14
                        Text { id: quoteName; visible: text !== ""; width: parent.width; elide: Text.ElideRight; text: line.msg && line.msg.quote ? (line.msg.quote.overrideSenderName || line.msg.quote.authorDisplayName || "") : ""; color: line.ink; font.family: line.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold }
                        Text { id: quoteText; width: parent.width; elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.Wrap; text: line.msg && line.msg.quote ? (line.msg.quote.text || "") : ""; color: line.sub; font.family: line.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: if (line.msg.quote.messageId) line.goTo(line.msg.quote.messageId) }
                }
                // A picture
                Image {
                    id: pic
                    visible: line.picture
                    readonly property real w0: line.msg && line.msg.dimensionsWidth ? line.msg.dimensionsWidth : 300
                    readonly property real h0: line.msg && line.msg.dimensionsHeight ? line.msg.dimensionsHeight : 200
                    readonly property real k: Math.min(1, Math.min(bubble.inner, 320) / w0, 320 / h0)
                    width: visible ? Math.max(80, w0 * k) : 0; height: visible ? Math.max(60, h0 * k) : 0
                    source: line.picture ? Chat.fileUrl(line.msg.file) : ""
                    sourceSize.width: 640
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    Rectangle { anchors.fill: parent; visible: pic.status !== Image.Ready; color: Look.dayBg; radius: Look.photoR }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: line.showPicture(line.msg) }
                }
                // A file (also voice messages and videos: they open in their app)
                Item {
                    id: fileBox
                    visible: line.hasFile
                    width: Math.min(bubble.inner, Math.max(220, fileCol.implicitWidth + 50 + fileBtns.width))
                    height: 44
                    Rectangle {
                        id: fileTile
                        width: Math.max(34, fileBadge.implicitWidth + 8); height: 40; radius: Look.square ? 0 : 3
                        color: Look.fileBg
                        Text {
                            id: fileBadge
                            anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 5
                            text: {
                                if (!line.msg || !line.msg.fileName) return ""
                                const ext = String(line.msg.fileName).split(".")
                                return ext.length > 1 ? ext.pop().toUpperCase().slice(0, 4) : qsTr("FILE")
                            }
                            color: Look.fileInk; font.family: line.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Black
                        }
                    }
                    Column {
                        id: fileCol
                        anchors.left: fileTile.right; anchors.leftMargin: 10
                        anchors.right: fileBtns.left; anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideMiddle; text: line.msg ? (line.msg.fileName || "") : ""; color: line.ink; font.family: line.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: {
                                if (!line.msg) return ""
                                const kinds = { Voice: qsTr("Voice message"), Audio: qsTr("Sound"), Video: qsTr("Video"), Webxdc: qsTr("Small app (opens on phones)"), Vcard: qsTr("Contact card") }
                                const k = kinds[line.msg.viewType]
                                const size = line.msg.fileBytes ? Chat.humanSize(line.msg.fileBytes) : ""
                                return [k, size].filter(x => x).join(" · ")
                            }
                            color: line.sub; font.family: line.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Row {
                        id: fileBtns
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        IconBtn { icon: "open"; tip: qsTr("Open (a copy in Downloads)"); onClicked: line.store.say(Chat.openFile(line.msg.file, line.msg.fileName) === "" ? Chat.lastError() : "") }
                        IconBtn { icon: "save"; tip: qsTr("Save in Downloads"); onClicked: { const p = Chat.saveCopy(line.msg.file, line.msg.fileName); line.store.say(p === "" ? Chat.lastError() : qsTr("Saved as %1 in Downloads.").arg(p.split("/").pop())) } }
                    }
                }
                // The words
                Text {
                    id: textItem
                    visible: text !== ""
                    width: Math.min(bubble.inner, Math.max(implicitWidth, 1))
                    text: line.msg && line.msg.text ? line.linked(line.msg.text) : ""
                    textFormat: Text.StyledText
                    wrapMode: Text.Wrap
                    color: line.ink
                    linkColor: line.mine ? "#FFFFFF" : Theme.c.accent
                    font.family: line.t.font; font.pixelSize: Theme.fs(13.5); lineHeight: 1.12
                    onLinkActivated: (url) => Chat.openLink(url)
                    HoverHandler { cursorShape: textItem.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.IBeamCursor }
                }
                // Time, edited, ticks
                Row {
                    id: metaRow
                    anchors.right: parent.right
                    spacing: 4
                    Text { visible: !!line.msg && line.msg.isEdited; text: qsTr("edited"); color: line.sub; font.family: line.t.font; font.pixelSize: Theme.fs(10.5); font.italic: true }
                    PathIcon { visible: !!line.msg && line.msg.isPinned; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.pin; size: 11; lineWidth: 2.2; color: line.sub }
                    Text { text: line.msg ? Chat.when(line.msg.timestamp, false) : ""; color: line.sub; font.family: line.t.font; font.pixelSize: Theme.fs(10.5) }
                    PathIcon {
                        id: tick
                        visible: line.mine
                        anchors.verticalCenter: parent.verticalCenter
                        readonly property int st: line.msg ? line.msg.state : 0
                        path: st === 24 ? Look.icons.warn : st === 28 ? Look.icons.checks : st === 26 ? Look.icons.check : Look.icons.clock
                        size: 13; lineWidth: 2.2
                        color: st === 24 ? (Look.mono ? Look.mineInk : "#FECACA") : line.sub
                        HoverTip {
                            target: tick; hovered: tickMouse.containsMouse
                            text: tick.st === 24 ? qsTr("Not sent: %1").arg((line.msg && line.msg.error) || qsTr("the relay refused it"))
                                : tick.st === 28 ? qsTr("Read") : tick.st === 26 ? qsTr("Delivered to the relay") : qsTr("Waiting to be sent")
                        }
                        MouseArea { id: tickMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true }
                    }
                }
            }
            MouseArea {
                anchors.fill: parent
                z: -1
                acceptedButtons: Qt.RightButton
                onClicked: (e) => { const p = mapToItem(null, e.x, e.y); line.menu(line.msg, p.x, p.y) }
            }
            TapHandler { acceptedButtons: Qt.LeftButton; onLongPressed: { const p = bubble.mapToItem(null, point.position.x, point.position.y); line.menu(line.msg, p.x, p.y) } }
        }
        // Reactions, under the bubble's edge
        Row {
            id: reactRow
            visible: !!line.msg && !!line.msg.reactions && line.msg.reactions.reactions.length > 0
            z: 2
            anchors.top: bubble.bottom; anchors.topMargin: -8
            x: line.mine ? bubble.x + bubble.width - width - 10 : bubble.x + 10
            spacing: 4
            Repeater {
                model: line.msg && line.msg.reactions ? line.msg.reactions.reactions : []
                Rectangle {
                    required property var modelData
                    height: 20; width: reactText.implicitWidth + 12; radius: Look.square ? 0 : 10
                    color: modelData.isFromSelf ? Look.hueSoft : Look.reactBg
                    border.width: 1; border.color: modelData.isFromSelf ? Look.hueFill : Look.reactLine
                    Text { id: reactText; anchors.centerIn: parent; text: modelData.emoji + (modelData.count > 1 ? " " + modelData.count : ""); color: Theme.c.text; font.family: line.t.font; font.pixelSize: Theme.fs(12) }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: line.store.react(line.msg.id, modelData.emoji) }
                }
            }
        }
    }
}
