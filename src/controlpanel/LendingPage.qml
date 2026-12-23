import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "LendWords.js" as W

// Security Center › Lending (src/lend/CONTRACT.md; the canvas board LendBack,
// "Afterwards"): every time this computer was lent, kept for a year on this
// disk only. Each lending is a row: who, what kind, when and how long, a lane
// of when it was used and what it adds up to; a click opens its note (the
// shell's window). A Partner's kept desktop can be removed here: its key is
// destroyed. Reached by its card in Security Center, by searching, and by
// security/lending. A borrower never sees it.
Column {
    id: view
    property var page                        // SecurityPage, for the way back
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var brass: Paint.hue(W.brass, t, c)
    // The history, newest first, and kept desktops whose lendings are older than the record.
    // A kept desktop is shown (its size, Remove desktop) on its newest lending only.
    readonly property var rows: {
        const list = Lend.history.slice()
        for (const k of Lend.kept) {
            let first = true
            for (let i = 0; i < list.length; ++i) {
                if (W.keptOf(list[i], [k]) === null) continue
                list[i] = Object.assign({}, list[i], { keptId: first ? k.id : "-" })
                first = false
            }
            if (first) list.push({ id: "", kind: "partner", name: k.name || "", since: k.last || k.since || 0, back: k.last || k.since || 0, kept: true, keptId: k.id })
        }
        return list
    }
    // The kept desktop that's lent just now can't be removed
    function lentNow(k) { return Lend.active && (Lend.status.space || "") === "kept" && (Lend.name || "").toLowerCase() === (k.name || "").toLowerCase() }

    Component.onCompleted: { Lend.refreshHistory(); Lend.refreshKept() }
    Connections {
        target: Lend
        function onFailed(why) { if ((Lend.problem || why) !== "" && view.host) view.host.toast(Lend.problem || why) }
        // Back from a lending: its note is in the record now
        function onStatusChanged() { if (Lend.state === "back" || Lend.state === "none") { Lend.refreshHistory(); Lend.refreshKept() } }
    }

    // The shell lends and shows notes (src/shell): its own windows, over this one
    function lend() {
        const why = ControlPanel.openAppWith("zirah-shell", ["--lend"], "zirah-shell")
        if (why !== "" && host) host.toast(qsTr("The desktop didn’t answer. Try again in a moment."))
    }
    function openNote(id) {
        if (!id) return
        const why = ControlPanel.openAppWith("zirah-shell", ["--lend-note", id], "zirah-shell")
        if (why !== "" && host) host.toast(qsTr("The note can’t be opened just now. Try again in a moment."))
    }
    function removeDesktop(k) {
        if (!host || !k) return
        host.confirm.ask(qsTr("Remove %1’s desktop?").arg(k.name || ""),
                         qsTr("Its key is destroyed, so nothing on it can be read back, by anyone. The next time you lend this computer to %1, it’s a fresh desktop.").arg(k.name || ""),
                         qsTr("Remove desktop"), () => Lend.removeKept(k.id))
    }

    component Words: Text {
        textFormat: Text.PlainText           // names the owner typed
        color: view.c.text
        font.family: view.t.font; font.pixelSize: Theme.fs(13)
        wrapMode: Text.Wrap
    }

    NetHead {
        page: view.page
        crumbs: [{ label: qsTr("Security Center"), view: "" }]
        title: qsTr("Lending")
        sub: qsTr("Every time you lent this computer, kept for a year. The notes stay on your disk only.")
        PushButton { primary: true; icon: W.icons.key; text: qsTr("Lend this computer…"); enabled: !Lend.active; onClicked: view.lend() }
    }

    // ---- lent now, or just back ----
    Rectangle {
        id: now
        readonly property string st: Lend.state
        readonly property bool back: st === "back" && (Lend.status.backId || "") !== ""
        visible: Lend.active || back
        width: parent.width
        height: Math.max(64, nowTexts.implicitHeight + 26)
        radius: view.c.radius
        color: view.c.mono ? view.c.bg : view.brass.wash
        border.width: 1
        border.color: view.c.mono ? view.c.text : view.brass.border
        Rectangle {
            id: nowMark
            x: 14; anchors.verticalCenter: parent.verticalCenter
            width: 38; height: 38; radius: view.c.square ? 0 : 19
            color: view.c.mono ? view.c.text : view.brass.mid
            PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2.2; path: W.icons.key; color: view.c.mono ? view.c.bg : "#FFFFFF" }
        }
        Column {
            id: nowTexts
            anchors { left: nowMark.right; leftMargin: 13; right: nowButton.visible ? nowButton.left : parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
            spacing: 2
            Words {
                width: parent.width
                text: now.back ? qsTr("Back from %1").arg(Lend.name)
                      : now.st === "preparing" || now.st === "ready" ? qsTr("Getting it ready for %1").arg(Lend.name)
                      : qsTr("Lent to %1 now").arg(Lend.name)
                font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
            }
            Words {
                width: parent.width
                readonly property var until: Number(Lend.status.until || 0)
                text: now.back ? qsTr("What happened is in the note.")
                      : until > 0 ? qsTr("Until %1. Only your password takes it back.").arg(Lend.timeText(until))
                      : qsTr("Until you take it back. Only your password takes it back.")
                color: view.c.muted; font.pixelSize: Theme.fs(12.5)
            }
        }
        PushButton {
            id: nowButton
            visible: now.back
            anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
            text: qsTr("Open the note")
            onClicked: view.openNote(Lend.status.backId || "")
        }
    }

    // ---- not lent yet ----
    Rectangle {
        visible: view.rows.length === 0
        width: parent.width; height: empty.implicitHeight + 44
        radius: view.c.radius; color: view.c.card
        border.width: 1; border.color: view.c.cardBorder
        Column {
            id: empty
            y: 22; width: parent.width
            spacing: 8
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 64; height: 64; radius: view.c.square ? 0 : 32
                color: view.c.mono ? view.c.bg : view.brass.soft
                border.width: view.c.mono ? 1.5 : 0; border.color: view.c.text
                PathIcon { anchors.centerIn: parent; size: 32; lineWidth: 2; path: W.icons.key; color: view.brass.ink }
            }
            Words { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("Not lent yet"); font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
            Words {
                x: 30; width: parent.width - 60; horizontalAlignment: Text.AlignHCenter
                text: qsTr("When you lend this computer, the other person gets a desktop of their own, walled off from yours. Afterwards, the note of what happened is kept here.")
                color: view.c.muted; font.pixelSize: Theme.fs(12.5)
            }
        }
    }

    // ---- every lending, newest first ----
    Rectangle {
        visible: view.rows.length > 0
        width: parent.width
        height: list.height + 12
        radius: view.c.radius; color: view.c.card
        border.width: 1; border.color: view.c.cardBorder
        Column {
            id: list
            x: 14; y: 6
            width: parent.width - 28
            Repeater {
                model: view.rows
                delegate: Item {
                    id: one
                    required property var modelData
                    required property int index
                    readonly property var kept: W.keptOf(modelData, Lend.kept)
                    readonly property bool canOpen: (modelData.id || "") !== ""
                    readonly property real side: Math.max(170, Math.min(230, list.width * 0.26))
                    width: list.width
                    height: Math.max(52, Math.max(who.implicitHeight, end.implicitHeight) + 18)
                    activeFocusOnTab: canOpen
                    Keys.onReturnPressed: view.openNote(modelData.id)
                    Keys.onSpacePressed: view.openNote(modelData.id)
                    Accessible.role: canOpen ? Accessible.Button : Accessible.StaticText
                    Accessible.name: (modelData.name || "") + ", " + W.kindLabel(modelData) + ". " + W.line(modelData) + ". " + W.summary(modelData, Lend.kept)
                    Accessible.description: canOpen ? qsTr("Opens the note") : ""
                    Rectangle {
                        anchors { fill: parent; leftMargin: -8; rightMargin: -8; topMargin: 2; bottomMargin: 2 }
                        radius: view.c.square ? 0 : 8
                        color: (rowMouse.containsMouse || one.activeFocus) && one.canOpen ? view.c.hover : "transparent"
                    }
                    Rectangle { visible: one.index < view.rows.length - 1; anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider }
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: one.canOpen ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: view.openNote(one.modelData.id)
                    }
                    Rectangle {
                        id: face
                        anchors.verticalCenter: parent.verticalCenter
                        width: 32; height: 32; radius: view.c.square ? 0 : 16
                        color: view.c.mono ? view.c.bg : view.brass.soft
                        border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                        PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2.2; path: W.iconOf(one.modelData); color: view.brass.ink }
                    }
                    Column {
                        id: who
                        anchors { left: face.right; leftMargin: 12; verticalCenter: parent.verticalCenter }
                        width: one.side
                        spacing: 2
                        Row {
                            width: parent.width
                            spacing: 6
                            Words { id: nameText; width: Math.min(implicitWidth, parent.width * 0.6); wrapMode: Text.NoWrap; elide: Text.ElideRight; text: one.modelData.name || ""; font.weight: Font.Bold }
                            Words { anchors.baseline: nameText.baseline; width: parent.width - nameText.width - 6; wrapMode: Text.NoWrap; elide: Text.ElideRight; text: W.kindLabel(one.modelData); color: view.c.muted; font.pixelSize: Theme.fs(12) }
                        }
                        Words { width: parent.width; wrapMode: Text.NoWrap; elide: Text.ElideRight; text: W.line(one.modelData); color: view.c.muted; font.pixelSize: Theme.fs(11.5) }
                    }
                    // (as drawn: a short lane after the name, the rest of the room to the summary)
                    LendingLane {
                        anchors { left: who.right; leftMargin: 14; verticalCenter: parent.verticalCenter }
                        width: Math.max(60, Math.min(170, end.x - who.x - who.width - 40))
                        head: one.modelData
                    }
                    Column {
                        id: end
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        width: one.side
                        spacing: 3
                        Words { width: parent.width; horizontalAlignment: Text.AlignRight; wrapMode: Text.NoWrap; elide: Text.ElideRight; text: W.summary(one.modelData, Lend.kept); color: view.c.muted; font.pixelSize: Theme.fs(11.5) }
                        // A Partner's kept desktop: removed here, its key destroyed
                        Text {
                            visible: one.kept !== null && !view.lentNow(one.kept)
                            anchors.right: parent.right
                            text: qsTr("Remove desktop")
                            color: view.c.mono ? view.c.text : view.c.accent
                            font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                            font.underline: view.c.mono || removeMouse.containsMouse
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Remove %1’s desktop").arg(one.modelData.name || "")
                            MouseArea { id: removeMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: view.removeDesktop(one.kept) }
                        }
                    }
                }
            }
        }
    }
}
