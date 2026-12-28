import QtQuick
import Zirah.Ui
import Zirah.Installer

// A maker's printer or scanner driver: the question for the printer box
// (docs/design.md, "The printer box"; the board PrinterDrivers, step 5). The
// box belongs to the computer, not to one person: one walled Debian 13 box
// with its own printing service, which reaches only its printers. What it
// takes, what it brings, its walls, and the administrator's password, which
// the shell asks for next.
FocusScope {
    id: view
    required property var info
    property var box: ({})
    signal cancelRequested()
    signal installRequested()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string name: info.name || ""
    readonly property var needs: info.needs || []
    readonly property bool scanner: needs.indexOf("scanner") >= 0
    readonly property bool printer: needs.indexOf("printer") >= 0
    readonly property bool here: box.here === true
    property bool explain: false
    implicitHeight: col.implicitHeight + 20 + 16
    focus: true
    Keys.onEscapePressed: view.cancelRequested()
    Keys.onReturnPressed: view.installRequested()
    Keys.onEnterPressed: view.installRequested()

    Column {
        id: col
        x: 22; y: 20
        width: parent.width - 44
        spacing: 13

        Row {
            width: parent.width
            spacing: 12
            BoxTag { width: 44; height: 44; size: 44; letter: view.box.letter || "P"; hue: view.box.hue || "#0F766E"; name: qsTr("The printer box") }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 56
                spacing: 2
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Into the printer box")
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: view.printer && view.scanner ? qsTr("%1 is a maker’s own printer and scanner driver. Zirah’s system can’t take it, so it goes into a walled box of its own.").arg(view.name)
                        : view.scanner ? qsTr("%1 is a maker’s own scanner driver. Zirah’s system can’t take it, so it goes into a walled box of its own.").arg(view.name)
                        : qsTr("%1 is a maker’s own printer driver. Zirah’s system can’t take it, so it goes into a walled box of its own.").arg(view.name)
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        // The facts: four small cards
        Row {
            id: facts
            width: parent.width
            spacing: 8
            readonly property real cell: (width - 3 * spacing) / 4
            Repeater {
                model: [{ big: view.info.sizeText || "", small: qsTr("This driver") },
                        view.here ? { big: view.box.boxSizeText || qsTr("Here"), small: view.box.madeText ? qsTr("The box, since %1").arg(view.box.madeText) : qsTr("The box is here") }
                                  : { big: view.box.sizeText || "", small: qsTr("Downloaded once, for the box") },
                        { big: qsTr("Daily"), small: qsTr("Debian’s security updates") },
                        { big: view.box.chip || "", small: qsTr("Made for this computer") }]
                delegate: Rectangle {
                    required property var modelData
                    width: facts.cell; height: 58
                    radius: view.c.square ? 0 : 9
                    color: Look.mono ? view.c.bg : view.t.dark ? Qt.rgba(1, 1, 1, 0.04) : Look.alpha(view.c.accent, 0.05)
                    border.width: 1; border.color: view.c.cardBorder
                    Column {
                        anchors.centerIn: parent
                        width: parent.width - 12
                        spacing: 2
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.big; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData.small; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
            }
        }

        // Its walls, as the board draws them
        Rectangle {
            width: parent.width
            height: walls.implicitHeight + 20
            radius: view.c.square ? 0 : 10
            color: "transparent"
            border.width: 1; border.color: view.c.cardBorder
            Grid {
                id: walls
                x: 12; y: 10
                width: parent.width - 24
                columns: 2
                rowSpacing: 7; columnSpacing: 12
                Repeater {
                    model: [{ ok: true, text: view.scanner && !view.printer ? qsTr("Only this scanner") : qsTr("Only its printers") },
                            { ok: true, text: qsTr("Printers on this network") },
                            { ok: false, text: qsTr("Anyone’s files") },
                            { ok: false, text: qsTr("The internet") }]
                    delegate: Row {
                        required property var modelData
                        width: (walls.width - walls.columnSpacing) / 2
                        spacing: 7
                        readonly property var tone: Look.hue(modelData.ok ? "#059669" : "#B91C1C")
                        Rectangle {
                            width: 18; height: 18; radius: view.c.square ? 0 : 9
                            color: parent.tone.bg; border.width: 1; border.color: parent.tone.border
                            PathIcon { anchors.centerIn: parent; size: 10; lineWidth: 2.2; path: modelData.ok ? Look.icons.check : Look.icons.cross; color: parent.parent.tone.ink }
                        }
                        Text { width: parent.width - 25; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: modelData.text; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
            }
        }

        // What it brings
        Column {
            width: parent.width
            spacing: 4
            Text { text: qsTr("What it brings"); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Repeater {
                model: [view.printer ? qsTr("Its printers’ descriptions, for Zirah’s own printing: your apps print as to any printer.") : "",
                        view.scanner ? qsTr("Its scanners, for Zirah Scan only.") : "",
                        view.needs.indexOf("init") >= 0 || view.needs.indexOf("service") >= 0 ? qsTr("Its own services, which run inside the box only.") : "",
                        view.here ? "" : qsTr("The box itself, the first time: Debian 13 and its printing service.")].filter(s => s !== "")
                delegate: Text {
                    required property string modelData
                    width: col.width; wrapMode: Text.Wrap
                    text: "• " + modelData
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }

        Text {
            visible: view.explain
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("The printer box is one Debian 13 box for the whole computer, with its own printing service. Zirah sends it the pages; it reaches only the printers you give it, never the internet or anyone’s files. Zirah updates it every day. Control Panel › Printers & Scanners shows it, and removes it with its drivers.")
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
        }

        Text {
            visible: Installer.error !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: Installer.error
            color: view.c.bad
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }

        Item {
            width: parent.width
            height: Math.max(buttons.height, footer.implicitHeight)
            Column {
                id: footer
                width: parent.width - buttons.width - 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("An administrator’s password is needed: Zirah can’t check a maker’s driver.")
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(11)
                }
                Text {
                    text: view.explain ? qsTr("Less about the box") : qsTr("What the box is")
                    color: view.c.accent
                    font.family: view.t.font; font.pixelSize: Theme.fs(11); font.underline: linkArea.containsMouse
                    Accessible.role: Accessible.Link
                    Accessible.name: text
                    Accessible.onPressAction: view.explain = !view.explain
                    MouseArea {
                        id: linkArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: view.explain = !view.explain
                    }
                }
            }
            Row {
                id: buttons
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PushButton { text: qsTr("Cancel"); onClicked: view.cancelRequested() }
                PushButton { text: qsTr("Put it in the printer box"); primary: true; onClicked: view.installRequested() }
            }
        }
    }
}
