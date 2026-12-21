import QtQuick
import Zirah.Ui
import Zirah.Shell

// A right click on the bell (TopBar.qml; the canvas board "NotifyAccess",
// step "The bell"): Do Not Disturb, for an hour or until tomorrow morning,
// the clock's "Apps that may notify you", and Notification settings. A plain
// click still opens the clock's list.
ShellMenu {
    id: menu
    menuWidth: 300
    readonly property string until: Notifications.quietUntil
    rows: [
        { heading: true, label: qsTr("Notifications") },
        { toggle: true, checked: Notifications.doNotDisturb, label: qsTr("Do Not Disturb"),
          sub: menu.until !== "" ? qsTr("Until %1").arg(Say.digits(menu.until)) : "",
          d: BarItems.icons.dnd, act: () => Notifications.doNotDisturb = !Notifications.doNotDisturb },
        { label: qsTr("For one hour"), d: BarItems.icons.timer, act: () => { Notifications.quietFor("hour"); Shell.closePanels() } },
        { label: qsTr("Until tomorrow morning"), d: BarItems.icons.weather, act: () => { Notifications.quietFor("morning"); Shell.closePanels() } },
        { gap: true, label: qsTr("Apps that may notify you…"), d: BarItems.icons.bell,
          act: () => { Notifications.showApps = true; Shell.togglePanel("clock") } },
        { label: qsTr("Notification settings…"), d: "M12 8.5a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7z M12 2.5v3 M12 18.5v3 M2.5 12h3 M18.5 12h3 M5.3 5.3l2.1 2.1 M16.6 16.6l2.1 2.1 M5.3 18.7l2.1-2.1 M16.6 7.4l2.1-2.1",
          act: () => { Shell.closePanels(); Shell.openSettingsPage("notifications") } }
    ]
}
