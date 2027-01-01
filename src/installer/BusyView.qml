import QtQuick
import Zirah.Ui
import Zirah.Installer

// Installing: the steps as a row of circles (the box's own the first time:
// its Linux, the walls, the app, into Apps), the progress, and how long is
// left. The window can be hidden: Zirah carries on and says when it's ready.
FocusScope {
    id: view
    required property var info
    property var box: ({})
    signal hideRequested()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string name: info.name || ""
    readonly property bool making: Installer.making
    readonly property bool boxed: info.kind !== "flatpak"
    // A Windows program: its own icon throughout, and its steps (the first one only when
    // the account's Windows apps are being made ready now)
    readonly property bool windows: info.kind === "windows"
    readonly property string action: Installer.windowsAction
    readonly property var steps: windows ? Installer.stages.filter(s => s.key !== "first" || view.making)
                               : making ? Installer.stages : Installer.stages.filter(s => s.key === "package" || s.key === "apps")
    implicitHeight: col.implicitHeight + 20 + 16
    focus: true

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
                BoxTag { visible: view.making && !view.windows; anchors.fill: parent; size: 44; letter: view.box.letter || "D"; hue: view.box.hue || "#BE123C" }
                PackageIcon { visible: !view.making || view.windows; anchors.fill: parent; size: 44; source: view.info.icon || "" }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 56
                spacing: 2
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: Installer.once ? qsTr("Opening %1…").arg(view.name)
                        : view.windows && view.making ? qsTr("Getting Windows apps ready")
                        : view.action === "keep" ? qsTr("Adding %1").arg(view.name)
                        : view.making ? qsTr("Making the %1").arg(view.box.title || "")
                        : qsTr("Installing %1").arg(view.name)
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: view.windows ? (view.making ? (Installer.once ? qsTr("The first time only. Then %1 opens.").arg(view.name)
                                                                         : qsTr("The first time only. Then %1 goes in.").arg(view.name))
                                                      : Installer.once ? qsTr("Nothing stays when it closes") : qsTr("Into a C: drive of its own"))
                        : view.making ? (Installer.once ? qsTr("The first time only. Then %1 opens in it.").arg(view.name)
                                                        : qsTr("The first time only. Then %1 goes in.").arg(view.name))
                        : view.boxed ? qsTr("Into the %1").arg(view.box.title || "") : ""
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        // The steps
        Item {
            visible: view.boxed && !Installer.waitingForPassword && view.steps.length > 0
            width: parent.width
            height: 96
            readonly property real cell: width / Math.max(1, view.steps.length)
            Repeater {
                model: view.steps
                delegate: Item {
                    id: st
                    required property var modelData
                    required property int index
                    readonly property string s: modelData.state
                    x: index * parent.cell; width: parent.cell; height: parent.height
                    // The line to the next one
                    Rectangle {
                        visible: st.index < view.steps.length - 1
                        x: parent.width / 2 + 18; y: 17
                        width: parent.width - 36; height: 2
                        color: st.s === "done" ? Look.okFill : Look.track
                    }
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 0
                        width: 36; height: 36; radius: view.c.square ? 0 : 18
                        color: st.s === "done" ? Look.okFill : st.s === "now" ? Look.accentSoft : view.c.card
                        border.width: st.s === "done" ? (Look.mono ? 1 : 0) : st.s === "now" ? 2 : 1
                        border.color: st.s === "now" ? Look.ring : Look.mono ? Look.ink : view.c.cardBorder
                        PathIcon {
                            anchors.centerIn: parent
                            size: 16; lineWidth: 2.2
                            path: st.s === "done" ? Look.icons.check
                                : ({ image: Look.icons.down, walls: Look.icons.shield, package: Look.icons.box, apps: Look.icons.apps,
                                     first: Look.icons.down, drive: Look.icons.window, running: Look.icons.gear })[st.modelData.key] || Look.icons.box
                            color: st.s === "done" ? (Look.mono ? view.c.bg : "#FFFFFF") : st.s === "now" ? Look.accent : view.c.muted
                        }
                    }
                    Column {
                        y: 42
                        width: parent.width
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: st.modelData.label; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        Text { width: parent.width - 4; x: 2; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: st.modelData.sub || ""; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
            }
        }

        // The progress
        Column {
            width: parent.width
            spacing: 6
            Item {
                width: parent.width
                height: progressText.implicitHeight
                Text {
                    id: progressText
                    width: parent.width - pct.width - 10
                    elide: Text.ElideRight
                    text: Installer.progress
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                }
                Text {
                    id: pct
                    anchors.right: parent.right
                    visible: Installer.fraction >= 0
                    text: Math.round(Installer.fraction * 100) + "%"
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            ProgressBar { width: parent.width; value: Installer.waitingForPassword ? -1 : Installer.fraction }
            Text {
                visible: !Installer.waitingForPassword && !Installer.once
                width: parent.width; wrapMode: Text.Wrap
                text: [Installer.timeLeft, qsTr("You can close this window: Zirah carries on and tells you when %1 is ready.").arg(view.name)]
                      .filter(s => s !== "").join(" ")
                color: view.c.muted
                font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }

        // A Windows program's installer open a minute: its window may never have come
        Rectangle {
            visible: Installer.installerSlow
            width: parent.width
            height: slowRow.implicitHeight + 18
            radius: view.c.square ? 0 : 8
            color: Look.mono ? view.c.bg : Look.alpha(Look.accent, Look.dark ? 0.12 : 0.06)
            border.width: Look.mono ? 2 : 1
            border.color: Look.mono ? Look.ink : Look.alpha(Look.accent, 0.35)
            Row {
                id: slowRow
                x: 12; y: 9
                width: parent.width - 24
                spacing: 10
                PathIcon { y: 2; size: 16; lineWidth: 2; path: Look.icons.window; color: Look.mono ? view.c.text : Look.accent }
                Text {
                    width: parent.width - 26 - stopIt.width - 10
                    anchors.verticalCenter: stopIt.verticalCenter
                    wrapMode: Text.Wrap
                    text: qsTr("If its installer’s window didn’t open, you can stop it.")
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
                PushButton { id: stopIt; text: qsTr("Stop it"); onClicked: Installer.stopInstaller() }
            }
        }

        Item {
            width: parent.width; height: 30
            PushButton {
                anchors.right: parent.right
                visible: !Installer.waitingForPassword && !Installer.once
                text: qsTr("Hide")
                onClicked: view.hideRequested()
            }
        }
    }
}
