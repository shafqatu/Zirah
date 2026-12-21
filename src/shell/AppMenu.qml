import QtQuick
import Zirah.Ui
import Zirah.Shell

// The focused app's menu: window actions and snap layouts. A web app
// (org.zirah.Site.*) starts with the browsers it can open in ("Open Teams
// in", Browsers: src/common/browserlist.h), ticked on the one it's in, and
// ends with Web app settings… and Quit; in Firefox it also has Back, Reload
// and Open in Firefox, since its window has no toolbar.
Item {
    id: menu
    readonly property var t: Theme.t
    readonly property string app: Shell.focused.app || ""
    readonly property bool site: app.startsWith("org.zirah.Site.")
    readonly property string siteId: site ? app.slice("org.zirah.Site.".length) : ""
    readonly property string siteName: Shell.focused.name || ""
    width: site ? 330 : 240
    height: col.implicitHeight + 12
    readonly property int viewId: Shell.focused.id || 0

    // Read again each time it opens: where the app is, and where it could go
    readonly property bool shown: Shell.openPanel === "appmenu"
    property var hosts: []
    property string current: ""
    function readHosts() {
        if (!site) { hosts = []; current = ""; return }
        Browsers.refresh()
        hosts = Browsers.hostsFor(siteId)
        current = Browsers.forSite(siteId)
    }
    onShownChanged: if (shown) readHosts()
    onSiteIdChanged: if (shown) readHosts()
    readonly property bool inFirefox: current === "" || current === "firefox"

    readonly property var icons: ({
        check: "M5 12.5l4.5 4.5L19 7.5",
        grid: "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z",
        x: "M6 6l12 12 M18 6L6 18"
    })

    component MenuItem: Rectangle {
        property string label: ""
        property string shortcut: ""
        property string icon: ""
        signal picked()
        width: col.width; height: 32
        radius: menu.t.popRadius > 0 ? 5 : 0
        color: m.containsMouse ? menu.t.hover : "transparent"
        PathIcon { visible: icon !== ""; x: 10; anchors.verticalCenter: parent.verticalCenter; size: 16; color: menu.t.text; path: icon }
        Text { x: icon !== "" ? 36 : 10; anchors.verticalCenter: parent.verticalCenter; text: label; color: menu.t.text; font.family: menu.t.font; font.pixelSize: Theme.fs(13) }
        Text { anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: shortcut; color: menu.t.muted; font.family: menu.t.font; font.pixelSize: Theme.fs(11) }
        MouseArea { id: m; anchors.fill: parent; hoverEnabled: true; onClicked: { picked(); Shell.closePanels() } }
    }

    // A browser the web app can open in: its made-up letter tile (no logos), a
    // tick on the one it's in, "your browser" on the one links open in
    component BrowserItem: Rectangle {
        id: bi
        required property var modelData
        readonly property bool on: modelData.current === true
        width: col.width; height: 34
        radius: menu.t.popRadius > 0 ? 6 : 0
        color: on ? menu.t.selBg : bm.containsMouse ? menu.t.hover : "transparent"
        Accessible.role: Accessible.RadioButton
        Accessible.name: modelData.name
        Accessible.checked: on
        Rectangle {
            id: tile
            x: 12; anchors.verticalCenter: parent.verticalCenter
            width: 20; height: 20
            readonly property bool mono: menu.t.style === "mono"
            radius: menu.t.popRadius > 0 ? 5 : 0
            color: mono ? "#FFFFFF" : bi.modelData.color
            border.width: mono ? 1.5 : 0
            border.color: "#000000"
            gradient: mono ? null : grad
            Gradient {
                id: grad
                GradientStop { position: 0; color: Qt.lighter(bi.modelData.color, 1.18) }
                GradientStop { position: 1; color: Qt.darker(bi.modelData.color, 1.15) }
            }
            Text { anchors.centerIn: parent; text: bi.modelData.letter; color: tile.mono ? "#000000" : "#FFFFFF"; font.family: menu.t.font; font.pixelSize: 10; font.weight: Font.Bold }
        }
        Text {
            x: 42; anchors.verticalCenter: parent.verticalCenter
            text: bi.modelData.name
            color: bi.on ? menu.t.selText : menu.t.text
            font.family: menu.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Medium
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Text {
                visible: bi.modelData.yours === true
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("your browser")
                color: bi.on ? menu.t.selText : menu.t.muted
                font.family: menu.t.font; font.pixelSize: Theme.fs(12)
            }
            PathIcon { visible: bi.on; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.4; color: menu.t.selText; path: menu.icons.check }
        }
        MouseArea {
            id: bm
            anchors.fill: parent
            hoverEnabled: true
            onClicked: {
                if (!bi.on) Browsers.moveApp(menu.siteId, bi.modelData.id)
                Shell.closePanels()
            }
        }
    }

    Column {
        id: col
        x: 6; y: 6
        width: parent.width - 12
        spacing: 0
        Text {
            visible: !menu.site
            x: 10; height: 28; verticalAlignment: Text.AlignVCenter
            text: menu.siteName; color: menu.t.muted
            font.family: menu.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium
        }

        // ---- a web app: where it opens
        Text {
            visible: menu.site
            x: 12; height: 28; verticalAlignment: Text.AlignVCenter
            text: qsTr("Open %1 in").arg(menu.siteName).toUpperCase()
            color: menu.t.muted
            font.family: menu.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.letterSpacing: 0.6
        }
        Column {
            visible: menu.site
            width: parent.width
            spacing: 2
            Repeater { model: menu.site ? menu.hosts : []; delegate: BrowserItem {} }
        }
        Text {
            visible: menu.site
            x: 12; width: parent.width - 24
            topPadding: 6; bottomPadding: 8
            wrapMode: Text.Wrap
            text: qsTr("Each browser keeps its own sign-in, so you sign in once more after moving.")
            color: menu.t.muted
            lineHeight: 1.1
            font.family: menu.t.font; font.pixelSize: Theme.fs(12)
        }
        Rectangle { visible: menu.site; width: parent.width; height: 1; color: menu.t.divider }
        MenuItem { visible: menu.site && menu.inFirefox; label: qsTr("Back"); shortcut: "Alt+←"; onPicked: Shell.siteCommand(menu.app, "back") }
        MenuItem { visible: menu.site && menu.inFirefox; label: qsTr("Reload"); shortcut: "Ctrl+R"; onPicked: Shell.siteCommand(menu.app, "reload") }
        MenuItem { visible: menu.site && menu.inFirefox; label: qsTr("Open this page in Firefox"); onPicked: Shell.siteCommand(menu.app, "open") }
        Rectangle { visible: menu.site && menu.inFirefox; width: parent.width; height: 1; color: menu.t.divider }

        // ---- the window
        MenuItem { visible: !menu.site; label: qsTr("New window"); onPicked: Shell.launch(menu.app) }
        MenuItem { label: qsTr("Minimize"); shortcut: "Super+H"; onPicked: Shell.minimizeWindow(menu.viewId, true) }
        MenuItem { label: Shell.focused.maximized ? qsTr("Restore") : qsTr("Maximize"); shortcut: "Super+M"; onPicked: Shell.toggleMaximize(menu.viewId) }
        MenuItem { label: Shell.focused.above ? qsTr("Unpin from top") : qsTr("Pin on top"); shortcut: "Super+Ctrl+T"; onPicked: Shell.toggleOnTop(menu.viewId) }
        Rectangle { width: parent.width; height: 1; color: menu.t.divider }
        SnapPicker { viewId: menu.viewId }
        Rectangle { width: parent.width; height: 1; color: menu.t.divider }
        MenuItem { visible: !menu.site; label: qsTr("Close window"); shortcut: "Super+Q"; onPicked: Shell.closeWindow(menu.viewId) }

        // ---- a web app: its settings, and quitting it
        MenuItem { visible: menu.site; icon: menu.icons.grid; label: qsTr("Web app settings…"); onPicked: Shell.openSettingsPage("webapps") }
        MenuItem {
            visible: menu.site
            icon: menu.icons.x
            label: qsTr("Quit %1").arg(menu.siteName)
            shortcut: menu.inFirefox ? "Ctrl+Q" : "Ctrl+Shift+Q"
            onPicked: Browsers.quitApp(menu.siteId)
        }
    }
}
