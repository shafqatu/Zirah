import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Mail
import "Icons.js" as Icons

// A New message another app started ("Send by email" through the Email
// portal, canvas board PrintEmail), in a window of its own over that app:
// "New message · from Lumen Photo". The message is Mail's ordinary one
// (Compose.qml) with what the app passed, a line saying which app started
// it, and any hidden copy (Bcc) the app added always shown. With no mail
// account yet it waits in Drafts beside an Add account card. Nothing is sent
// until the person presses Send.
Window {
    id: win
    width: 790; height: 712
    minimumWidth: 620; minimumHeight: 520
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: draft && draft.fromApp ? qsTr("New message · from %1").arg(draft.fromApp.name) : qsTr("New message")

    property var draft: null
    property var mainWindow: null

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // What Compose asks of the window it's in
    property int certRevision: mainWindow ? mainWindow.certRevision : 0
    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }
    function closeCompose() { win.close() }
    function addAccount(provider) { accountSheet.openFor(provider || "") }
    property alias menu: contextMenu
    property alias picker: attachPicker
    onClosing: destroyTimer.start()
    Timer { id: destroyTimer; interval: 1; onTriggered: win.destroy() }

    // ---- commands: the message's own list (src/ui/CommandList.qml); its
    // buttons and keys run run(id) as in the main window ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Mail")
        helpAbout: "app:org.zirah.Mail"
        spelling: true     // Edit › Next Misspelt Word, Check Spelling Here (SpellCheck.qml)
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), { id: "compose", title: qsTr("Compose"), icon: Icons.drafts }]
        entries: () => [
            { id: "addAccount", menu: "file", label: qsTr("Add Account…"), words: qsTr("gmail outlook imap sign in") },
            { id: "closeMessage", menu: "file", label: qsTr("Close"), shortcut: "Esc", words: qsTr("cancel") }
        ].concat(composer.commandEntries(true))
        onTriggered: (id) => win.run(id)
    }
    property alias commandList: commands
    function run(id) {
        if (id === "addAccount") addAccount("")
        else if (id === "closeMessage") close()
        else composer.act(id)
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Escape"; enabled: !accountSheet.visible && !attachPicker.visible; onActivated: win.run("closeMessage") }

    Component.onCompleted: Qt.callLater(composer.focusFirst)

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            commands: commands
        }

        Panel {
            id: panel
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: frame.width - 2 * frame.gap
            height: frame.height - y - frame.gap
            Compose {
                id: composer
                anchors.fill: parent
                draft: win.draft
                host: win
            }
        }

        AccountSheet { id: accountSheet; host: win }
        AttachPicker { id: attachPicker; host: win }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 120
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 40
            width: Math.min(toastText.implicitWidth + 32, frame.width - 40)
            height: toastText.implicitHeight + 18
            Text {
                id: toastText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, frame.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
        }

        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
        ContextMenu { id: contextMenu }
    }
}
