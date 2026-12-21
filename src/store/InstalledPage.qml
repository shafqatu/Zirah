import QtQuick
import Zirah.Ui
import Zirah.Store

// Installed, as on the board: the space store apps take (one copy for every
// account) as a bar, then every app biggest first with the runtimes they
// share, and where apps from websites and drivers are listed instead.
Item {
    id: page
    readonly property var t: Theme.t
    readonly property var info: Store.revision >= 0 ? Store.installedPage() : ({})
    readonly property var hero: Look.heroOf("#2563EB")
    readonly property var segHues: ["#94A3B8", "#DB2777", "#0284C7", "#E11D48", "#4F46E5", "#F59E0B"]
    // Apps on their way from outside this window (Control Panel › Browser: zirah-browser)
    readonly property var arriving: Object.keys(Store.jobs || {}).filter((k) => Store.jobs[k].outside === true)
        .map((k) => ({ id: k, name: Store.jobs[k].name || k, developer: qsTr("On its way from Flathub") }))

    function rowMenu(button, row) {
        const entries = [{ id: "open", label: qsTr("Open") }, { id: "page", label: qsTr("Its page") }]
        const back = (Store.app(row.id) || {}).backVersion || ""
        if (back !== "") entries.push({ id: "back", label: qsTr("Go back to %1…").arg(back) })
        entries.push({ separator: true })
        entries.push({ id: "remove", label: qsTr("Remove for everyone…"), danger: true })
        win.popMenu(button, entries, (id) => {
            if (id === "open") Store.launch(row.id)
            else if (id === "page") win.openApp(row.id)
            else if (id === "back") updatesHelp.goBack(row)
            else if (id === "remove") win.askRemove(row)
        })
    }
    QtObject {
        id: updatesHelp
        function goBack(row) {
            const a = Store.app(row.id)
            win.ask(qsTr("Go back to %1 %2?").arg(a.name).arg(a.backVersion),
                    qsTr("Zirah gets %1 again from Flathub and keeps %2 at it until you let it update. Its data stays where it is; if the newer version saved it in a new way, the older one may not open the newest.").arg(a.backVersion).arg(a.name),
                    qsTr("Go back"), () => Store.goBack(row.id), { danger: false })
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 22; y: 18
            width: flick.width - 44
            spacing: 14

            Column {
                spacing: 2
                Text { text: qsTr("Installed"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold }
                Text {
                    text: Store.autoUpdate ? qsTr("From Zirah Store, for everyone on this computer. They update by themselves.")
                                           : qsTr("From Zirah Store, for everyone on this computer.")
                    color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }

            // ---- the space ----
            Rectangle {
                width: parent.width; height: Math.max(96, barCol.implicitHeight + 36, statusCol.implicitHeight + 32)
                radius: Look.heroR
                border.width: 1; border.color: page.hero.border
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: page.hero.a }
                    GradientStop { position: 1; color: page.hero.b }
                }
                Column {
                    id: totalCol
                    x: 18; anchors.verticalCenter: parent.verticalCenter
                    width: 220
                    spacing: 2
                    Text { text: page.info.totalText; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.Bold }
                    Text { text: (page.info.count === 1 ? qsTr("1 app · one copy for every account") : qsTr("%1 apps · one copy for every account").arg(page.info.count)); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Column {
                    id: barCol
                    x: totalCol.x + totalCol.width + 14; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - statusCol.width - 40
                    spacing: 8
                    Row {
                        width: parent.width; height: 8
                        Repeater {
                            model: page.info.segments
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                width: page.info.total > 0 ? barCol.width * modelData.bytes / page.info.total : 0
                                height: 8
                                color: Look.mono ? (index % 2 === 0 ? "#000000" : "#FFFFFF") : page.segHues[index % page.segHues.length]
                                border.width: Look.mono ? 1 : 0; border.color: "#000000"
                            }
                        }
                    }
                    Flow {
                        width: parent.width
                        spacing: 12
                        Repeater {
                            model: page.info.segments
                            delegate: Row {
                                required property var modelData
                                required property int index
                                spacing: 5
                                Rectangle { width: 8; height: 8; radius: Look.square ? 0 : 4; anchors.verticalCenter: parent.verticalCenter
                                            color: Look.mono ? (index % 2 === 0 ? "#000000" : "#FFFFFF") : page.segHues[index % page.segHues.length]
                                            border.width: Look.mono ? 1 : 0; border.color: "#000000" }
                                Text { text: modelData.name + " " + modelData.text; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                }
                Column {
                    id: statusCol
                    anchors.right: parent.right; anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: 190
                    spacing: 3
                    Row {
                        spacing: 5
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.check; size: 13; lineWidth: 2.4; color: Look.tone("ok").ink }
                        Text {
                            text: page.info.lastCheckAgo < 0 ? qsTr("Not checked yet") : page.info.lastCheckAgo < 2 ? qsTr("Checked a minute ago") : page.info.lastCheckAgo < 60 ? qsTr("Checked %1 minutes ago").arg(page.info.lastCheckAgo) : qsTr("Checked %1").arg(page.info.lastCheck)
                            color: Look.tone("ok").ink; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                        }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        visible: page.info.waiting > 0
                        text: (page.info.waiting === 1 ? qsTr("1 update waits") : qsTr("%1 updates wait").arg(page.info.waiting)) + (Store.metered().metered ? qsTr(" for a network that isn’t metered") : "")
                        color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Text {
                        visible: page.info.waiting > 0
                        text: qsTr("See Updates")
                        color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Button; Accessible.name: qsTr("See Updates")
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.go("updates") }
                    }
                }
            }

            // ---- every app ----
            Rectangle {
                width: parent.width
                height: list.implicitHeight + 2 + foot.height
                radius: Look.ir
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                clip: true
                Column {
                    id: list
                    width: parent.width
                    Text {
                        visible: page.info.count === 0 && page.arriving.length === 0
                        width: parent.width; height: 80
                        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                        text: qsTr("No apps from the store yet. Discover has some to start with.")
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    // Being installed outside this window (a browser from Control Panel › Browser)
                    Repeater {
                        model: page.arriving
                        delegate: InstalledRow {
                            required property var modelData
                            required property int index
                            width: list.width
                            row: modelData
                            first: index === 0
                        }
                    }
                    Repeater {
                        model: page.info.rows
                        delegate: InstalledRow {
                            required property var modelData
                            required property int index
                            width: list.width
                            row: modelData
                            first: index === 0 && page.arriving.length === 0
                            onMore: (button) => page.rowMenu(button, modelData)
                            onOpen: win.openApp(modelData.id)
                        }
                    }
                    InstalledRow {
                        visible: page.info.hasShared
                        width: list.width
                        shared: true
                        row: page.info.shared
                    }
                }
                Rectangle {
                    id: foot
                    anchors.bottom: parent.bottom
                    width: parent.width; height: 40
                    color: "transparent"
                    Rectangle { width: parent.width; height: 1; color: Look.line }
                    Row {
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        spacing: 7
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 8h.01 M11 12h1v5h1"; size: 14; lineWidth: 2; color: Theme.c.muted }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Apps from a website (.deb, .rpm, AppImage) and drivers are in one list in Control Panel › Software."); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Text {
                        anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Open Software")
                        color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Button; Accessible.name: qsTr("Open Software")
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Store.startProgram("zirah-control-panel", ["--page", "software"]) }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
