import QtQuick
import Zirah.Ui
import Zirah.Terminal

// Explain (F14): what went wrong with a command that failed, from Zirah's own
// AI on this computer. It's handed the command, how it ended and its last
// lines, nothing else; it never goes online. The answer streams in.
Glass {
    id: card
    kind: "menu"
    signal closeRequested()
    readonly property var t: Theme.t
    property string command: ""
    property int exitCode: 0
    property string aiId: ""
    property string answer: ""
    property string error: ""
    property bool done: false
    readonly property bool busy: aiId !== "" && !done && error === ""
    // The person lets the assistant read text they hand it (Control Panel › Professor)
    readonly property bool available: Ai.present && Ai.on && ((Ai.status.sees || {}).selection === true)
                                      && ["asleep", "ready", "working", "starting"].includes(Ai.status.state || "")
    width: 460
    height: Math.min(col.implicitHeight + 28, 420)
    visible: false
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("What went wrong")

    function ask(command, exitCode, output) {
        stop()
        card.command = command
        card.exitCode = exitCode
        answer = ""; error = ""; done = false; aiId = ""
        visible = true
        forceActiveFocus()
        if (!available) return
        const lines = output.split("\n").slice(-60).join("\n").slice(-6000)
        aiId = Ai.ask({
            source: "Terminal", kind: "text", purpose: "chat",
            handed: [{ kind: "text", label: qsTr("The output of “%1”").arg(command.split("\n")[0].slice(0, 60)), size: lines.length }],
            messages: [{ role: "user", content:
                "I ran this command in Zirah Terminal (Zirah is a Linux desktop built on Debian 13):\n$ " + command +
                "\nIt ended with exit code " + exitCode + ". The last lines it printed:\n" + lines +
                "\n\nIn a few short sentences: what went wrong, and what can I try?" }]
        })
    }
    function stop() { if (busy) Ai.stop(aiId) }
    function close() { stop(); visible = false; closeRequested() }
    Keys.onEscapePressed: close()

    Connections {
        target: Ai
        function onToken(id, t) { if (id === card.aiId) card.answer += t }
        function onDone(id, r) {
            if (id !== card.aiId) return
            if (r.text) card.answer = r.text
            card.done = true
            if (r.stopped && card.answer === "") card.error = qsTr("Stopped before it said anything.")
        }
        function onFailed(id, why) { if (id === card.aiId) card.error = why }
    }

    MouseArea { anchors.fill: parent }   // presses on the card stay on it
    Column {
        id: col
        x: 16; y: 14
        width: parent.width - 32
        spacing: 10
        Row {
            width: parent.width
            spacing: 10
            Rectangle {
                width: 30; height: 30
                radius: card.t.appRadius > 0 ? 15 : 0
                color: Qt.rgba(Theme.c.accent.r, Theme.c.accent.g, Theme.c.accent.b, 0.16)
                PathIcon {
                    anchors.centerIn: parent; size: 17; lineWidth: 2; color: Theme.c.accent
                    path: "M12 3l1.8 4.6L18.5 9l-4.7 1.6L12 15l-1.8-4.4L5.5 9l4.7-1.4z M18 15l.9 2.1L21 18l-2.1.9L18 21l-.9-2.1L15 18l2.1-.9z"
                }
            }
            Column {
                width: parent.width - 40 - 30
                spacing: 2
                Text {
                    width: parent.width
                    text: qsTr("What went wrong")
                    color: Theme.c.text
                    font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    text: "❯ " + card.command.split("\n")[0] + "  ·  " + qsTr("exit %1").arg(card.exitCode)
                    color: Theme.c.muted
                    font.family: card.t.monoFont; font.pixelSize: Theme.fs(11.5)
                }
            }
            Rectangle {
                width: 26; height: 26
                radius: card.t.appRadius > 0 ? 13 : 0
                color: closeMouse.containsMouse ? Theme.c.hover : "transparent"
                PathIcon { anchors.centerIn: parent; size: 11; lineWidth: 2.6; path: "M6 6L18 18 M18 6L6 18"; color: Theme.c.text }
                MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: card.close() }
                HoverTip { target: closeMouse; hovered: closeMouse.containsMouse; text: qsTr("Close") + " (Esc)" }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Close")
            }
        }
        Flickable {
            width: parent.width
            height: Math.min(answerText.implicitHeight, 260)
            contentHeight: answerText.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Text {
                id: answerText
                width: parent.width
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: !card.available ? qsTr("Explain needs Zirah’s AI, on this computer, and leave to read text you hand it. Both are in Control Panel › Professor.")
                    : card.error !== "" ? card.error
                    : card.answer !== "" ? String(card.answer).replace(/<think>[\s\S]*?(<\/think>|$)/g, "").replace(/\*\*/g, "").trim()
                    : qsTr("Reading the output…")
                color: card.error !== "" || !card.available ? Theme.c.muted : Theme.c.text
                font.family: card.t.font; font.pixelSize: Theme.fs(13)
                lineHeight: 1.15
            }
        }
        // A band that runs while the answer comes (no spinning circle)
        Rectangle {
            visible: card.busy && card.answer === ""
            width: parent.width; height: 3
            radius: 1.5
            color: Theme.c.hover
            clip: true
            Rectangle {
                width: parent.width / 4; height: parent.height
                radius: 1.5
                color: Theme.c.accent
                NumberAnimation on x {
                    running: card.busy && !Theme.reduceMotion
                    loops: Animation.Infinite
                    from: -card.width / 4; to: card.width
                    duration: Theme.durRun
                }
            }
        }
        Row {
            width: parent.width
            spacing: 8
            Text {
                width: parent.width - copyButton.width - 8
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.Wrap
                text: qsTr("Zirah’s own AI, on this computer. It never goes online.")
                color: Theme.c.muted
                font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
            }
            FButton {
                id: copyButton
                text: qsTr("Copy")
                enabled: card.done && card.answer !== ""
                onClicked: TerminalApp.copyText(answerText.text)
            }
        }
    }
}
