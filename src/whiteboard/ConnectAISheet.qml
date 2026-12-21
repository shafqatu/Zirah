import QtQuick
import Zirah.Ui
import Zirah.Whiteboard

// Connect to AI… (board menu): Whiteboard into the AI apps on this computer
// with one click, and out again (aiconnect.h). An app added can then draw on
// and change the board open here; the person sees it doing so and can stop it.
// Nothing goes on the internet; an organization can turn it off (AllowAI).
Sheet {
    id: sheet
    readonly property var apps: WhiteboardApp.aiApps
    readonly property var ai: WhiteboardApp.ai
    readonly property var found: apps.apps.filter((a) => a.found)
    readonly property var missing: apps.apps.filter((a) => !a.found)
    property bool other: false
    property string problem: ""
    property string copied: ""
    title: qsTr("Connect to AI")
    subtitle: ""
    cardWidth: 560
    onVisibleChanged: if (visible) { apps.refresh(); other = false; problem = ""; copied = "" }
    Timer { id: copiedTimer; interval: 2000; onTriggered: sheet.copied = "" }

    component Note: Text {
        width: parent.width
        wrapMode: Text.Wrap
        color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    component Code: Rectangle {
        id: code
        property string text
        property string kind
        width: parent.width
        height: codeText.implicitHeight + 16
        radius: Tokens.btnRadius
        color: Tokens.codeBg
        border.width: 1; border.color: Tokens.line
        Text {
            id: codeText
            x: 10; y: 8
            width: parent.width - 20 - copyCode.width
            text: code.text
            wrapMode: Text.WrapAnywhere
            color: Tokens.text; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5)
        }
        PushButton {
            id: copyCode
            anchors.right: parent.right; anchors.rightMargin: 6; anchors.top: parent.top; anchors.topMargin: 6
            fontSize: 12; padding: 10
            text: sheet.copied === code.kind ? qsTr("Copied") : qsTr("Copy")
            onClicked: { sheet.apps.copy(code.text); sheet.copied = code.kind; copiedTimer.restart() }
        }
    }

    // ---- turned off by the organization ----
    Text {
        objectName: "aiBarred"
        visible: !sheet.apps.allowed
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("Your organization has turned off AI apps' access to Whiteboard on this computer.")
        color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
    }

    Note {
        visible: sheet.apps.allowed && !sheet.other
        text: qsTr("An AI app you add can draw diagrams, circuits, chip architecture, Mermaid and waveforms on the board open here, and change what's on it. "
                   + "You see it at work, with its name, and can stop it. It all stays on this computer.")
    }

    // ---- the apps found here ----
    Column {
        objectName: "aiApps"
        visible: sheet.apps.allowed && !sheet.other
        width: parent.width
        spacing: 0
        Text {
            visible: sheet.found.length === 0
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("No AI apps that Whiteboard knows are on this computer. Use Other App… for any app that takes MCP servers.")
            color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
        Repeater {
            model: sheet.found
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                objectName: "aiApp_" + modelData.id
                width: parent.width; height: 54
                Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: Tokens.line }
                Rectangle {
                    id: badge
                    anchors.verticalCenter: parent.verticalCenter
                    width: 30; height: 30
                    radius: Tokens.square ? 0 : 8
                    color: Tokens.mono ? "transparent" : Qt.rgba(124 / 255, 58 / 255, 237 / 255, Tokens.dark ? 0.25 : 0.1)
                    border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                    Text {
                        anchors.centerIn: parent
                        text: row.modelData.name.charAt(0)
                        color: Tokens.mono ? Tokens.ink : (Tokens.dark ? "#C4B5FD" : "#6D28D9")
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                    }
                }
                Column {
                    anchors.left: badge.right; anchors.leftMargin: 12
                    anchors.right: action.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: row.modelData.name
                        color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: row.modelData.added
                              ? (row.modelData.skills ? qsTr("Added, with Whiteboard's skills.") + " " : qsTr("Added.") + " ") + row.modelData.note
                              : row.modelData.note || row.modelData.where
                        color: row.modelData.added ? Tokens.okInk : Tokens.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                PushButton {
                    id: action
                    objectName: "aiAdd_" + row.modelData.id
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    text: row.modelData.added ? qsTr("Remove") : qsTr("Add")
                    primary: !row.modelData.added
                    onClicked: sheet.problem = row.modelData.added ? sheet.apps.remove(row.modelData.id) : sheet.apps.add(row.modelData.id)
                }
            }
        }
        Text {
            visible: sheet.missing.length > 0
            width: parent.width
            topPadding: 8
            wrapMode: Text.Wrap
            text: qsTr("Also works with %1.").arg(sheet.missing.map((a) => a.name).join(", "))
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        Text {
            width: parent.width
            topPadding: 6
            wrapMode: Text.Wrap
            text: qsTr("ChatGPT's app only connects to servers on the internet, which would put your board online. Use Codex, OpenAI's app on your computer, instead.")
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    // ---- another app ----
    Column {
        objectName: "aiOther"
        visible: sheet.apps.allowed && sheet.other
        width: parent.width
        spacing: 10
        readonly property var snip: sheet.other ? sheet.apps.snippets() : ({})
        Note { text: qsTr("Most AI apps take MCP servers in a JSON file like this:") }
        Code { kind: "mcp"; text: parent.snip.mcp || "" }
        Note { text: qsTr("Codex and others with TOML settings:") }
        Code { kind: "toml"; text: parent.snip.toml || "" }
        Note { text: qsTr("For function calling (Ollama, llama.cpp, OpenAI's API), the tools as JSON, and one tool from a script:") }
        Code { kind: "schema"; text: parent.snip.schema || "" }
        Code { kind: "call"; text: parent.snip.call || "" }
    }

    Text {
        objectName: "aiProblem"
        visible: sheet.problem !== ""
        width: parent.width
        wrapMode: Text.Wrap
        text: sheet.problem
        color: Tokens.err; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    Rectangle { width: parent.width; height: 1; color: Tokens.line }
    Item {
        width: parent.width; height: 32
        PushButton {
            objectName: "aiOtherButton"
            visible: sheet.apps.allowed
            anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
            text: sheet.other ? qsTr("Back") : qsTr("Other App…")
            onClicked: sheet.other = !sheet.other
        }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton {
                visible: sheet.ai.stopped
                text: qsTr("Let AI Apps Change the Board")
                onClicked: sheet.ai.allow()
            }
            PushButton {
                primary: true
                text: qsTr("Done")
                onClicked: sheet.close()
            }
        }
    }
}
