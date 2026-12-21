import QtQuick
import Zirah.Ui
import Zirah.Shell

// "⋯" on a notification (NotificationCard.qml), or a right click on it: how
// its app may notify you, in one click (the canvas board "NotifyAccess",
// step "On a notification"). The choice is kept at once; a short card says
// what changed, with Undo (NotifyUndoCard.qml). In a menu card of its own,
// under the banner (SecurityPrompts.qml) or over the clock's list (ClockPanel.qml).
Item {
    id: box
    property var note: ({})
    signal done()
    readonly property var t: Theme.t
    readonly property string app: note.app || note.summary || ""
    readonly property string mode: note.mode || "banners"
    width: 290
    height: menu.height + 2
    function pick(m) {
        if (m !== mode) Notifications.choose(note.key, m)
        box.done()
    }
    Glass { kind: "menu"; anchors.fill: parent }
    ShellMenu {
        id: menu
        x: 1; y: 1
        menuWidth: 288
        Keys.onEscapePressed: box.done()
        rows: [
            { heading: true, label: qsTr("%1 may notify you with").arg(box.app) },
            { radio: true, checked: box.mode === "banners", label: qsTr("Banners and the list"),
              sub: box.mode === "banners" ? qsTr("As now") : qsTr("A banner for a few seconds, then the clock’s list"), act: () => box.pick("banners") },
            { radio: true, checked: box.mode === "list", label: qsTr("Only the list"), sub: qsTr("Quietly, in the clock’s list"), act: () => box.pick("list") },
            { radio: true, checked: box.mode === "off", label: qsTr("Nothing: don’t allow %1").arg(box.app), act: () => box.pick("off") },
            { gap: true, label: qsTr("Notification settings…"), d: "M12 8.5a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7z M12 2.5v3 M12 18.5v3 M2.5 12h3 M18.5 12h3 M5.3 5.3l2.1 2.1 M16.6 16.6l2.1 2.1 M5.3 18.7l2.1-2.1 M16.6 7.4l2.1-2.1",
              act: () => { box.done(); Shell.closePanels(); Shell.openSettingsPage("notifications") } }
        ]
    }
    Component.onCompleted: menu.forceActiveFocus()
}
