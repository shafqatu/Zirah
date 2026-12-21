import QtQuick
import Zirah.Ui
import Zirah.Shell

// One of Nearby Share's cards (NearbyAgent, nearby.h), drawn with the
// security questions in SecurityPrompts.qml, as on the canvas board
// "Nearby Share › Asking you":
//   ask        who wants to send what; Decline / Accept (Decline leads for programs)
//   receiving  progress, Stop
//   message    a text or link from a phone: Copy, Open
//   done       what came in: Show in Files
// It never takes the keyboard (the surface doesn't), so typing elsewhere
// can't accept anything.
Rectangle {
    id: card
    property var item: ({})
    property real now: Date.now() / 1000
    readonly property var t: Theme.t
    readonly property string kind: item.kind || ""
    readonly property var from: item.from || item.peer || ({})
    readonly property bool square: t.popRadius === 0
    readonly property bool mono: t.style === "mono"
    // Charcoal behind the card (dark looks, Glass included): the key chip's words go lighter
    readonly property bool onDark: !!t.dark
    readonly property color muted: t.muted
    property bool always: false

    radius: t.popRadius
    color: t.popSolid
    border.width: 1
    border.color: t.popBorder
    height: body.implicitHeight + 32
    Accessible.role: Accessible.AlertMessage
    Accessible.name: titleText.text

    Timer { interval: 1000; repeat: true; running: card.kind === "ask"; onTriggered: card.now = Date.now() / 1000 }

    // As Files words sizes: SI units, one decimal under 10
    function sizeWords(b) {
        if (b === undefined || b === null) return ""
        if (b < 1000) return b === 1 ? qsTr("1 byte") : qsTr("%1 bytes").arg(Math.round(b))
        const units = ["kB", "MB", "GB", "TB"]
        let u = -1
        while (b >= 999.5 && u < 3) { b /= 1000; u++ }
        return b.toFixed(b < 9.95 ? 1 : 0) + " " + units[u]
    }
    function who() { return from.alias || qsTr("A device") }
    function whereFrom() {
        const parts = []
        if (from.platform) parts.push(from.platform)
        parts.push(from.known ? qsTr("a device you know") : from.proven ? qsTr("a new device") : qsTr("its key not shown"))
        if (!from.known && (item.typedCode || item.everyone)) parts.push(qsTr("it typed your code"))
        return parts.join(" · ")
    }
    function plural(n, one, many) { return (n === 1 ? one : many).arg(n) }
    function whatWords() {
        const n = item.count || 0, p = item.photos || 0, v = item.videos || 0
        if (p === n && n > 0) return plural(n, qsTr("a photo"), qsTr("%1 photos"))
        if (p + v === n && n > 0) return qsTr("%1 and %2").arg(plural(p, qsTr("a photo"), qsTr("%1 photos"))).arg(plural(v, qsTr("a video"), qsTr("%1 videos")))
        return plural(n, qsTr("a file"), qsTr("%1 items"))
    }
    function glyphFor(mime, name) {
        if (/^image\//.test(mime)) return "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15.5 8.5h.01"
        if (/^video\//.test(mime)) return "M4 6h16v12H4z M10 9.5l5 2.5-5 2.5z"
        if (/^audio\//.test(mime)) return "M9 18V6l10-2v12 M9 18a3 3 0 1 1-3-3 M19 16a3 3 0 1 1-3-3"
        if (/pdf/.test(mime)) return "M6 3h9l4 4v14H6z M14 3v5h5 M9 14h6 M9 17h4"
        return "M6 3h9l4 4v14H6z M14 3v5h5"
    }

    Column {
        id: body
        x: 16; y: 16
        width: parent.width - 32
        spacing: 11

        Row {
            width: parent.width
            spacing: 11
            AppTile { size: 34; appId: "org.zirah.Nearby"; anchors.verticalCenter: parent.verticalCenter }
            Column {
                width: parent.width - 45
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text {
                    id: titleText
                    width: parent.width; wrapMode: Text.Wrap
                    color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    text: card.kind === "ask" ? (card.item.programs > 0 && card.item.count === card.item.programs
                                                 ? qsTr("“%1” wants to send you a program").arg(card.who())
                                                 : qsTr("%1 wants to send you %2").arg(card.who()).arg(card.whatWords()))
                        : card.kind === "receiving" ? qsTr("Receiving from %1").arg(card.who())
                        : card.kind === "message" ? qsTr("%1 sent you a message").arg(card.who())
                        : qsTr("Received from %1").arg(card.who())
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    color: card.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                    text: card.kind === "receiving" ? qsTr("%1 of %2 · %3/s").arg(card.item.done).arg(card.item.count).arg(card.sizeWords(card.item.speed || 0))
                        : card.kind === "done" ? card.plural((card.item.items || []).length, qsTr("%1 item · Downloads › Nearby"), qsTr("%1 items · Downloads › Nearby"))
                        : card.whereFrom()
                }
            }
        }

        // ---- ask: what it is
        Flow {
            visible: card.kind === "ask"
            width: parent.width
            spacing: 6
            Repeater {
                model: (card.item.files || []).slice(0, 6)
                delegate: Rectangle {
                    required property var modelData
                    height: 26; width: Math.min(body.width, chipText.implicitWidth + 36)
                    radius: card.square ? 0 : 6
                    color: modelData.program ? Qt.alpha(card.t.warn !== undefined ? card.t.warn : "#F59E0B", 0.16) : Qt.alpha(card.t.text, 0.06)
                    border.width: card.mono ? 1 : 0; border.color: card.t.text
                    PathIcon { x: 7; anchors.verticalCenter: parent.verticalCenter; size: 14; color: card.t.text; path: card.glyphFor(modelData.mime || "", modelData.name) }
                    Text {
                        id: chipText
                        x: 27; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 33; elide: Text.ElideMiddle
                        text: modelData.name; color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
        }
        Row {
            visible: card.kind === "ask"
            width: parent.width
            spacing: 8
            Rectangle {
                height: 20; width: keyText.implicitWidth + 16
                radius: card.square ? 0 : 10
                color: card.mono ? "transparent" : Qt.alpha(card.from.known ? "#16A34A" : "#D97706", 0.15)
                border.width: card.mono ? 1 : 0; border.color: card.t.text
                Text {
                    id: keyText
                    anchors.centerIn: parent
                    text: card.from.known ? qsTr("Same key as before") : card.from.proven ? qsTr("New device") : qsTr("Key not shown")
                    color: card.mono ? card.t.text : card.from.known ? (card.onDark ? "#4ADE80" : "#15803D") : (card.onDark ? "#FBBF24" : "#B45309")
                    font.family: card.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x
                elide: Text.ElideRight
                text: card.sizeWords(card.item.total) + (card.item.count > 6 ? " · " + qsTr("%n more", "", card.item.count - 6) : "")
                color: card.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        // Programs are called out; Decline leads
        Rectangle {
            visible: card.kind === "ask" && card.item.programs > 0
            width: parent.width; height: progText.implicitHeight + 18
            radius: card.square ? 0 : 8
            color: card.mono ? "transparent" : Qt.alpha("#F59E0B", 0.14)
            border.width: 1; border.color: card.mono ? card.t.text : Qt.alpha("#D97706", 0.45)
            Text {
                id: progText
                x: 10; y: 9; width: parent.width - 20; wrapMode: Text.Wrap
                text: qsTr("It includes a program. Only accept it if you asked for it; Files never runs it by itself.")
                color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Text {
            visible: card.kind === "ask" && card.item.room === false
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("There isn’t room for it on this computer.")
            color: card.t.danger !== undefined ? card.t.danger : "#DC2626"; font.family: card.t.font; font.pixelSize: Theme.fs(12)
        }

        // ---- receiving: progress
        Rectangle {
            visible: card.kind === "receiving"
            width: parent.width; height: 6; radius: card.square ? 0 : 3
            color: Qt.alpha(card.t.text, 0.12)
            border.width: card.mono ? 1 : 0; border.color: card.t.text
            Rectangle {
                height: parent.height; radius: parent.radius
                width: parent.width * Math.min(1, (card.item.got || 0) / Math.max(1, card.item.total || 1))
                color: card.mono ? card.t.text : card.t.accent
            }
        }

        // ---- message: the words, and a link to open on a click
        Rectangle {
            visible: card.kind === "message"
            width: parent.width; height: msgText.implicitHeight + 18
            radius: card.square ? 0 : 8
            color: Qt.alpha(card.t.text, 0.06)
            border.width: card.mono ? 1 : 0; border.color: card.t.text
            Text {
                id: msgText
                x: 10; y: 9; width: parent.width - 20
                wrapMode: Text.Wrap; maximumLineCount: 8; elide: Text.ElideRight
                textFormat: Text.PlainText
                text: card.item.text || ""
                color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }

        // ---- the buttons, at the right; "Always accept from …" fills what's left of the line.
        // (Anchored, not inside the right-to-left Row: there a width taken from
        // the item's own x grows with every layout pass and the shell spins.)
        Item {
            width: parent.width
            height: Math.max(buttons.height, alwaysBox.visible ? 30 : 0)
            Row {
                id: buttons
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                layoutDirection: Qt.RightToLeft
                // ask
                PushButton {
                    visible: card.kind === "ask"
                    primary: !(card.item.programs > 0)
                    enabled: card.item.room !== false
                    text: qsTr("Accept")
                    onClicked: Nearby.answer(card.item.id, true, card.always)
                }
                PushButton {
                    visible: card.kind === "ask"
                    primary: card.item.programs > 0 || card.item.room === false
                    text: qsTr("Decline")
                    onClicked: Nearby.answer(card.item.id, false, false)
                }
                // receiving
                PushButton { visible: card.kind === "receiving"; text: qsTr("Stop"); onClicked: Nearby.stop(card.item.session) }
                // message
                PushButton { visible: card.kind === "message"; text: qsTr("Close"); onClicked: Nearby.dismiss(card.item.id) }
                PushButton { visible: card.kind === "message"; text: qsTr("Copy"); onClicked: Nearby.copy(card.item.text) }
                PushButton { visible: card.kind === "message" && !!card.item.link; primary: true; text: qsTr("Open link"); onClicked: { Nearby.openLink(card.item.link); Nearby.dismiss(card.item.id) } }
                // done
                PushButton { visible: card.kind === "done"; text: qsTr("Close"); onClicked: Nearby.dismiss(card.item.id) }
                PushButton {
                    visible: card.kind === "done"
                    primary: true
                    text: qsTr("Show in Files")
                    onClicked: {
                        const items = card.item.items || []
                        Nearby.showFiles(items.length > 0 ? items[0].path : (card.item.saveDir || ""))
                        Nearby.dismiss(card.item.id)
                    }
                }
            }
            // "Always accept from …" (a device whose key it showed), at the left
            Item {
                id: alwaysBox
                visible: card.kind === "ask" && card.from.proven && !(card.item.programs > 0)
                anchors.left: parent.left
                anchors.right: buttons.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                height: 30
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 7
                    Rectangle {
                        width: 16; height: 16; anchors.verticalCenter: parent.verticalCenter
                        radius: card.square ? 0 : 4
                        color: card.always ? (card.mono ? card.t.text : card.t.accent) : "transparent"
                        border.width: card.always && !card.mono ? 0 : 1.5
                        border.color: card.mono ? card.t.text : Qt.alpha(card.t.text, 0.4)
                        PathIcon { anchors.centerIn: parent; visible: card.always; size: 12; lineWidth: 3; color: card.mono ? card.t.popSolid : "#FFFFFF"; path: "M5 12.5l4.5 4.5L19 7.5" }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Always accept from %1").arg(card.who())
                        width: Math.max(40, parent.parent.width - 30)
                        elide: Text.ElideRight
                        color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: card.always = !card.always }
            }
        }

        Text {
            visible: card.kind === "ask"
            width: parent.width; wrapMode: Text.Wrap
            color: card.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
            text: qsTr("Saves in Downloads › Nearby · declines by itself in %1 s").arg(Math.max(0, Math.ceil((card.item.until || 0) - card.now)))
        }
    }
}
