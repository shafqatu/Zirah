import QtQuick
import Zirah.Ui
import Zirah.Shell

// A right click on the top bar (TopBar.qml): arrange the bar on the bar
// itself (ArrangeBar.qml), take the item under the pointer off the bar when
// it may leave, or open its settings (Control Panel › Appearance › Top bar).
// The canvas board "TopBarYourWay", step "Right-click the bar".
ShellMenu {
    id: menu
    readonly property string item: Shell.openPanel === "barmenu" ? (Shell.barPlace("barmenu").item || "") : ""
    menuWidth: 260
    rows: [{ label: qsTr("Arrange the top bar…"), d: BarItems.icons.grip, act: () => Shell.arrangeBar(true) }].concat(
        item !== "" && BarItems.canLeave(item)
            ? [{ label: qsTr("Hide %1").arg(BarItems.name(item)), d: BarItems.icons.hide,
                 act: () => { Shell.closePanels(); Shell.setTopBar("show." + item, "off") } }] : [],
        [{ label: qsTr("Top bar settings…"), d: BarItems.icons.settings, gap: true,
           act: () => { Shell.closePanels(); Shell.openSettingsPage("appearance/topbar") } }])
}
