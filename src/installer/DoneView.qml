import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Installer

// Installed: the app on the dock with its box's badge, a drag to the Trash
// drawn beside it, and what living in the box means.
FocusScope {
    id: view
    required property var info
    property var box: ({})
    signal closeRequested()
    signal openRequested()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string name: info.name || ""
    // A maker's driver put in the printer box (src/printbox): its printers, not an app
    readonly property bool printBox: info.box === "printer"
    readonly property var printDone: Installer.printDone || ({})
    readonly property bool boxed: !printBox && (info.kind === "deb" || info.kind === "rpm" || info.kind === "appimage")
    // A Windows program: an ordinary app (no box badge); an installer may have added several
    readonly property bool windows: info.kind === "windows"
    readonly property bool canOpen: Installer.doneApps.length > 0
    readonly property bool several: windows && Installer.doneApps.length > 1
    function iconOf(app) { const i = (app || {}).icon || ""; return i.startsWith("/") ? "file://" + i : i }
    implicitHeight: col.implicitHeight + 20 + 16
    focus: true
    Keys.onReturnPressed: if (canOpen || printBox) view.openRequested()
    Keys.onEnterPressed: if (canOpen || printBox) view.openRequested()
    Keys.onEscapePressed: view.closeRequested()

    Column {
        id: col
        x: 22; y: 20
        width: parent.width - 44
        spacing: 14

        Row {
            width: parent.width
            spacing: 12
            Item {
                width: 44; height: 44
                PackageIcon { visible: !view.printBox; anchors.fill: parent; size: 44; source: view.windows ? view.iconOf(Installer.doneApps[0]) || view.info.icon || "" : view.info.icon || "" }
                BoxTag { visible: view.printBox; anchors.fill: parent; size: 44; letter: "P"; hue: "#0F766E"; name: qsTr("The printer box") }
                BoxTag { visible: view.boxed; x: 44 - 15; y: 44 - 15; size: 18; letter: view.box.letter || "D"; hue: view.box.hue || "#BE123C"; name: view.box.title || qsTr("Debian apps box") }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 56
                spacing: 2
                Text { width: parent.width; wrapMode: Text.Wrap; text: view.printBox ? qsTr("%1 is in the printer box").arg(view.name) : view.windows && Installer.windowsAction === "keep" ? qsTr("%1 is in Applications").arg(view.name) : qsTr("%1 is installed").arg(view.name); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: view.printBox ? ((view.printDone.added || []).length > 0
                                               ? qsTr("Added: %1. Your apps print to it as to any printer.").arg((view.printDone.added || []).join(", "))
                                               : view.printDone.models === 1 ? qsTr("It knows 1 printer. Add yours in Printers & Scanners: it’s offered there when it’s found.")
                                               : view.printDone.models > 1 ? qsTr("It knows %n printers. Add yours in Printers & Scanners: it’s offered there when it’s found.", "", view.printDone.models)
                                               : view.printDone.scanner ? qsTr("Zirah Scan finds its scanners.")
                                               : qsTr("Add your printer in Printers & Scanners."))
                        : view.windows ? (view.several ? qsTr("It added %1 apps to Applications, search and the dock.").arg(Installer.doneApps.length)
                                                       : view.canOpen ? qsTr("In Applications, search and the dock.")
                                                       : qsTr("Its installer added nothing to open. Its C: drive is in Control Panel › Software."))
                        : !view.canOpen && view.boxed ? (Installer.doneCommands.length ? qsTr("It has no window of its own: type %1 in Zirah Terminal.").arg(Installer.doneCommands.join(", "))
                                                                                      : qsTr("It has no window of its own, so it isn’t in Apps."))
                        : view.boxed ? qsTr("In Apps, search and the dock. The %1 says where it lives.").arg(view.box.letter || "D")
                        : qsTr("In Applications and the launcher.")
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        // The dock, with the app on it and the way out
        Rectangle {
            visible: (view.boxed || view.windows) && view.canOpen && !view.several
            width: parent.width; height: 108
            radius: view.c.square ? 0 : 10
            color: Look.mono ? view.c.bg : view.t.dark ? Qt.rgba(1, 1, 1, 0.04) : Look.alpha(view.c.accent, 0.06)
            border.width: 1; border.color: view.c.cardBorder
            clip: true
            Text {
                anchors.horizontalCenter: dock.horizontalCenter
                anchors.horizontalCenterOffset: 40
                y: 9
                text: qsTr("Drag to the Trash to remove")
                color: view.c.muted
                font.family: view.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Medium
            }
            Shape {
                id: arc
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                readonly property real x1: dock.x + appCell.x + 20
                readonly property real x2: dock.x + trashCell.x + 20
                ShapePath {
                    strokeColor: view.c.muted; strokeWidth: 1.5; fillColor: "transparent"
                    strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]
                    PathSvg { path: "M" + arc.x1 + " " + (dock.y - 4) + " Q" + ((arc.x1 + arc.x2) / 2) + " 18 " + arc.x2 + " " + (dock.y - 6) }
                }
                ShapePath {
                    strokeColor: view.c.muted; strokeWidth: 1.5; fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    PathSvg { path: "M" + (arc.x2 - 6) + " " + (dock.y - 12) + " L" + arc.x2 + " " + (dock.y - 6) + " L" + (arc.x2 + 5) + " " + (dock.y - 13) }
                }
            }
            Rectangle {
                id: dock
                anchors.horizontalCenter: parent.horizontalCenter
                y: parent.height - height - 12
                width: dockRow.implicitWidth + 16; height: 52
                radius: view.c.square ? 0 : 14
                color: Look.mono ? view.c.bg : view.t.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(1, 1, 1, 0.75)
                border.width: 1; border.color: Look.mono ? Look.ink : view.c.cardBorder
                Row {
                    id: dockRow
                    anchors.centerIn: parent
                    spacing: 8
                    AppIcon { size: 40; appId: "org.zirah.Files"; icon: "system-file-manager" }
                    AppIcon { size: 40; appId: "org.zirah.Terminal"; icon: "utilities-terminal" }
                    Item {
                        id: appCell
                        width: 40; height: 40
                        PackageIcon { anchors.fill: parent; size: 40; source: view.windows ? view.iconOf(Installer.doneApps[0]) || view.info.icon || "" : view.info.icon || "" }
                        BoxTag { visible: !view.windows; x: 40 - 13; y: 40 - 13; size: 16; letter: view.box.letter || "D"; hue: view.box.hue || "#BE123C"; name: view.box.title || qsTr("Debian apps box") }
                    }
                    AppIcon { size: 40; appId: "org.zirah.ControlPanel"; icon: "preferences-system" }
                    Rectangle { width: 1; height: 32; anchors.verticalCenter: parent.verticalCenter; color: view.c.divider }
                    Item { id: trashCell; width: 40; height: 40; AppIcon { anchors.fill: parent; size: 40; appId: "user-trash"; icon: "user-trash" } }
                }
            }
        }

        // An installer that added several apps: each, to open
        Rectangle {
            visible: view.several
            width: parent.width
            height: appsCol.implicitHeight + 12
            radius: view.c.square ? 0 : 10
            color: view.c.card
            border.width: 1; border.color: view.c.cardBorder
            Column {
                id: appsCol
                x: 6; y: 6
                width: parent.width - 12
                Repeater {
                    model: view.several ? Installer.doneApps.slice(0, 6) : []
                    delegate: Item {
                        id: appRow
                        required property var modelData
                        required property int index
                        width: appsCol.width; height: 44
                        PackageIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 30; source: view.iconOf(appRow.modelData) }
                        Text {
                            x: 48; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 48 - openBtn.width - 16; elide: Text.ElideRight
                            text: appRow.modelData.name || ""
                            color: view.c.text
                            font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                        PushButton {
                            id: openBtn
                            anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Open")
                            onClicked: { if (Installer.openWindowsApp(appRow.index)) view.closeRequested(); else view.failedToOpen() }
                        }
                        Rectangle { visible: appRow.index > 0; width: parent.width; height: 1; color: view.c.divider }
                    }
                }
            }
        }

        Column {
            visible: view.boxed || view.windows || view.printBox
            width: parent.width
            spacing: 9
            Repeater {
                model: view.printBox ? [{ d: Look.icons.box, hue: "#0F766E", title: qsTr("Lives in the printer box"), text: qsTr("Walled: it reaches only its printers, never the internet or anyone’s files.") },
                                        { d: Look.icons.refresh, hue: "#059669", title: qsTr("Updated every day"), text: qsTr("Zirah brings Debian’s security updates into the box.") },
                                        { d: Look.icons.trash, hue: "#64748B", title: qsTr("Removed in Printers & Scanners"), text: qsTr("With its printers, or the whole box with every driver in it.") }]
                     : view.windows ? [{ d: Look.icons.window, hue: "#2563EB", title: qsTr("In a C: drive of its own"), text: qsTr("Walled: it sees your visible folders, never your hidden settings or other apps.") },
                                       { d: Look.icons.gear, hue: "#7C3AED", title: qsTr("Its Windows settings"), text: qsTr("In Control Panel › Software: its folders, drives, network and how it’s drawn.") },
                                       { d: Look.icons.trash, hue: "#64748B", title: qsTr("Goes with a drag to the Trash"), text: qsTr("Zirah removes it with its drive.") }]
                    : [{ d: Look.icons.box, hue: view.box.hue || "#BE123C", title: qsTr("Lives in the %1").arg(view.box.title || ""), text: qsTr("Walled from the system. It sees your visible folders only.") },
                        { d: Look.icons.refresh, hue: "#059669", title: qsTr("Updates by itself"), text: qsTr("The box updates its packages every day, and the repositories its apps added.") },
                        view.canOpen ? { d: Look.icons.trash, hue: "#64748B", title: qsTr("Goes with a drag to the Trash"), text: qsTr("Zirah takes it out of the box, with the parts only it needed.") }
                                     : { d: Look.icons.trash, hue: "#64748B", title: qsTr("Removed in Control Panel › Software"), text: qsTr("Zirah takes it out of the box, with the parts only it needed.") }]
                delegate: Item {
                    required property var modelData
                    readonly property var tone: Look.hue(modelData.hue)
                    width: col.width; height: Math.max(30, rowTexts.implicitHeight)
                    Rectangle {
                        width: 28; height: 28; radius: view.c.square ? 0 : 7
                        color: tone.bg; border.width: 1; border.color: tone.border
                        PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; path: modelData.d; color: tone.ink }
                    }
                    Column {
                        id: rowTexts
                        x: 40; width: parent.width - 40
                        Text { width: parent.width; text: modelData.title; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
        }

        Item {
            width: parent.width; height: 30
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton { text: qsTr("Close"); onClicked: view.closeRequested() }
                PushButton { visible: view.canOpen && !view.several; text: qsTr("Open"); primary: true; onClicked: view.openRequested() }
                PushButton { visible: view.printBox; text: qsTr("Open Printers & Scanners"); primary: true; onClicked: view.openRequested() }
            }
        }
        Text {
            id: message
            visible: text !== ""
            width: parent.width; wrapMode: Text.Wrap
            color: view.c.bad
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    function failedToOpen() { message.text = qsTr("%1 didn’t start. Try it from Applications.").arg(view.name) }
}
