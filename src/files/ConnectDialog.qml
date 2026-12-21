import QtQuick
import Zirah.Ui
import Zirah.Files

// Connect to Server: an address (smb://… or sftp://…), a user name and a
// password (never kept). The first time an SSH computer is met, its key's
// fingerprint is shown to check before anything is sent to it.
Item {
    id: dialog
    anchors.fill: parent
    visible: false
    z: 110
    property string error: ""
    property string trustHost: ""
    property string fingerprint: ""
    signal closed()
    signal opened(string path)
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property var parsed: NetPlaces.parse(address.text)

    function ask(prefill) {
        address.text = prefill || ""
        user.text = parsed.user || ""
        password.text = ""
        error = ""; trustHost = ""; fingerprint = ""
        visible = true
        address.input.forceActiveFocus()
        address.input.cursorPosition = address.text.length
    }
    function close() { if (NetPlaces.busy) return; visible = false; password.text = ""; closed() }
    function go() {
        if (NetPlaces.busy) return
        error = ""
        if (parsed.error) { error = parsed.error; return }
        NetPlaces.connectTo(address.text, user.text, password.text)
    }
    Connections {
        target: NetPlaces
        function onConnectedTo(path) { if (!dialog.visible) return; password.text = ""; dialog.visible = false; dialog.closed(); dialog.opened(path) }
        function onFailed(message) { if (dialog.visible) { dialog.error = message; dialog.trustHost = "" } }
        function onNeedsTrust(host, fingerprint) { dialog.trustHost = host; dialog.fingerprint = fingerprint }
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: 470
        height: col.implicitHeight + 44
        Keys.onEscapePressed: dialog.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Connect to Server")

        Column {
            id: col
            x: 22; y: 22
            width: parent.width - 44
            spacing: 12
            Text { text: qsTr("Connect to Server"); color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }

            // ---- the first time: is this the right computer? ----
            Rectangle {
                visible: dialog.trustHost !== ""
                width: parent.width
                height: trustCol.implicitHeight + 24
                radius: dialog.square ? 0 : 10
                color: dialog.mono ? "transparent" : Qt.rgba(Qt.color(dialog.t.warnDot).r, Qt.color(dialog.t.warnDot).g, Qt.color(dialog.t.warnDot).b, dialog.t.dark ? 0.16 : 0.12)
                border.width: 1
                border.color: dialog.mono ? dialog.t.text : Qt.rgba(Qt.color(dialog.t.warnDot).r, Qt.color(dialog.t.warnDot).g, Qt.color(dialog.t.warnDot).b, 0.5)
                Column {
                    id: trustCol
                    x: 12; y: 12
                    width: parent.width - 24
                    spacing: 6
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("First time connecting to %1").arg(dialog.trustHost)
                        color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Check this is the right computer: its key should read")
                        color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Text {
                        width: parent.width; wrapMode: Text.WrapAnywhere
                        text: dialog.fingerprint
                        color: dialog.t.text; font.family: dialog.t.monoFont || "monospace"; font.pixelSize: Theme.fs(12)
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("If you’re not sure, ask whoever looks after it. Files remembers it, and won’t connect if it ever changes.")
                        color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            Column {
                visible: dialog.trustHost === ""
                width: parent.width
                spacing: 6
                Text { text: qsTr("Address"); color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Field {
                    id: address
                    width: parent.width
                    height: Math.max(32, Theme.fs(13) + 18)
                    mono: true
                    name: qsTr("Address")
                    placeholder: "smb://nas.local/photos"
                    warn: dialog.error !== "" && dialog.parsed.error !== undefined
                    onEdited: dialog.error = ""
                    onAccepted: dialog.go()
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Windows or Samba: smb://computer/shared-folder · SSH: sftp://computer/folder")
                    color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Row {
                visible: dialog.trustHost === ""
                width: parent.width
                spacing: 8
                Column {
                    width: (parent.width - 8) / 2
                    spacing: 6
                    Text { text: qsTr("User name"); color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Field { id: user; width: parent.width; height: Math.max(32, Theme.fs(13) + 18); name: qsTr("User name"); placeholder: dialog.parsed.kind === "smb" ? qsTr("guest if empty") : qsTr("you if empty"); onAccepted: password.input.forceActiveFocus() }
                }
                Column {
                    width: (parent.width - 8) / 2
                    spacing: 6
                    Text { text: qsTr("Password"); color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Field { id: password; width: parent.width; height: Math.max(32, Theme.fs(13) + 18); name: qsTr("Password"); placeholder: dialog.parsed.kind === "sftp" ? qsTr("or your SSH key") : ""; input.echoMode: TextInput.Password; onAccepted: dialog.go() }
                }
            }
            Text {
                visible: dialog.error !== "" || NetPlaces.busy
                width: parent.width; wrapMode: Text.Wrap
                text: NetPlaces.busy ? qsTr("Connecting…") : dialog.error
                color: NetPlaces.busy || dialog.mono ? dialog.t.muted : dialog.t.danger
                font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Item {
                width: parent.width; height: buttons.height
                Row {
                    id: buttons
                    anchors.right: parent.right
                    spacing: 8
                    FButton { text: qsTr("Cancel"); enabled: !NetPlaces.busy; onClicked: { if (dialog.trustHost !== "") dialog.trustHost = ""; else dialog.close() } }
                    FButton {
                        text: dialog.trustHost !== "" ? qsTr("Trust and Connect") : qsTr("Connect")
                        primary: true
                        enabled: !NetPlaces.busy && address.text.trim() !== ""
                        onClicked: { if (dialog.trustHost !== "") { dialog.trustHost = ""; NetPlaces.trustAndConnect() } else dialog.go() }
                    }
                }
            }
        }
    }
}
