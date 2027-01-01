import QtQuick
import Zirah.Ui
import Zirah.Installer

// A part of Windows a Windows program needs and Zirah can't include (Microsoft's
// Visual Basic 6 runtime: src/windows/parts.h). zirah-windows opens this window
// before the program starts: the program and the part, what it is and how big,
// Microsoft's page and terms, and Get it from Microsoft (or Not now). Then how far
// the fetching is, with Stop; a problem and Try again; ready, and the program opens.
FocusScope {
    id: view
    required property var info
    signal closeRequested()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var p: Installer.part
    readonly property string stage: Installer.partStage
    readonly property string name: info.name || qsTr("This program")
    readonly property string maker: p.maker || "Microsoft"
    implicitHeight: col.implicitHeight + 22 + 18
    focus: true
    Keys.onEscapePressed: view.closeRequested()
    Keys.onReturnPressed: if (view.stage === "ask" || view.stage === "error") Installer.getPart()
    Keys.onEnterPressed: if (view.stage === "ask" || view.stage === "error") Installer.getPart()

    function size(b) {
        if (!b) return ""
        if (b < 1e6) return qsTr("%1 kB").arg(Math.max(1, Math.round(b / 1e3)))
        return b >= 10e6 ? qsTr("%1 MB").arg(Math.round(b / 1e6)) : qsTr("%1 MB").arg((b / 1e6).toLocaleString(Qt.locale(), "f", 1))
    }

    Column {
        id: col
        x: 26; y: 22
        width: parent.width - 52
        spacing: 12

        // The program, and the part from Microsoft going into it
        Item {
            width: parent.width; height: 104
            Row {
                anchors.centerIn: parent
                spacing: 10
                Column {
                    spacing: 7
                    PackageIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 72; height: 72; size: 72; source: view.info.icon || "" }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(implicitWidth, 150)
                        elide: Text.ElideRight
                        text: view.name
                        color: view.c.muted
                        font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                }
                Item {
                    width: 46; height: 72
                    PathIcon {
                        anchors.centerIn: parent
                        size: 20; lineWidth: 2.4
                        path: Look.icons.arrow
                        color: view.stage === "done" ? Look.ok : view.c.muted
                        rotation: 180
                    }
                }
                Column {
                    spacing: 7
                    // The part: a library, a page with Windows' four panes on it
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 72; height: 72
                        radius: view.c.square ? 0 : 14
                        color: Look.mono ? view.c.bg : Look.alpha(Look.accent, Look.dark ? 0.16 : 0.09)
                        border.width: Look.mono ? 2 : 1
                        border.color: Look.mono ? Look.ink : Look.alpha(Look.accent, 0.45)
                        PathIcon { anchors.centerIn: parent; size: 34; lineWidth: 2; path: Look.icons.window; color: Look.mono ? view.c.text : Look.accent }
                        // Kept: a tick on it
                        Rectangle {
                            visible: view.stage === "done"
                            x: parent.width - 24; y: parent.height - 24
                            width: 28; height: 28
                            radius: view.c.square ? 0 : 14
                            color: Look.mono ? view.c.text : Look.ok
                            border.width: 2; border.color: Look.mono ? view.c.bg : view.t.popSolid
                            PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.4; path: Look.icons.check; color: Look.mono ? view.c.bg : "#FFFFFF" }
                        }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(implicitWidth, 170)
                        elide: Text.ElideRight
                        text: (view.p.title || "")
                        color: view.c.muted
                        font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                }
            }
        }

        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: view.stage === "done" ? qsTr("%1 has its part of Windows").arg(view.name)
                                        : qsTr("%1 needs a part of Windows").arg(view.name)
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }

        // What it is, where it comes from, and how big
        Text {
            visible: view.stage === "ask"
            width: parent.width; wrapMode: Text.Wrap
            lineHeight: 1.12
            text: qsTr("It needs %1’s %2, which Zirah isn’t allowed to include. Zirah can get it from %1 for you: a %3 download, of which Zirah keeps %4. You get it once, for all your Windows apps.")
                  .arg(view.maker).arg((view.p.title || "")).arg(view.size(view.p.size)).arg(view.size(view.p.keep))
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Column {
            visible: view.stage === "ask"
            width: parent.width
            spacing: 6
            TickRow {
                path: Look.icons.shield; fontSize: 11.5
                text: qsTr("Checked: Zirah uses it only if it’s exactly %1’s own file.").arg(view.maker)
            }
            TickRow {
                path: Look.icons.trash; ink: view.c.muted; fontSize: 11.5
                text: view.p.package
                      ? qsTr("It comes in %1. Zirah takes out only the runtime (version %2) and throws the rest away.").arg(view.p.package).arg(view.p.version || "")
                      : qsTr("Zirah keeps only the runtime (version %1) and throws the rest away.").arg(view.p.version || "")
            }
            // Microsoft's page about it, in the browser
            Item {
                width: parent.width; height: link.implicitHeight + 2
                PathIcon { y: 1; size: 14; lineWidth: 1.8; path: Look.icons.globe; color: Look.accent }
                Text {
                    id: link
                    x: 22
                    width: parent.width - 22
                    wrapMode: Text.Wrap
                    text: qsTr("About it on %1’s website").arg(view.maker)
                    color: Look.accent
                    font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
                    font.underline: linkArea.containsMouse || linkArea.activeFocus
                    MouseArea {
                        id: linkArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        activeFocusOnTab: true
                        onClicked: Installer.openPartPage()
                        Keys.onSpacePressed: Installer.openPartPage()
                        Accessible.role: Accessible.Link
                        Accessible.name: link.text
                    }
                }
            }
        }

        // Fetching it, or taking the runtime out
        Column {
            visible: view.stage === "getting" || view.stage === "unpack" || view.stage === "done"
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
                    visible: Installer.fraction >= 0 && view.stage === "getting"
                    text: Math.round(Installer.fraction * 100) + "%"
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            ProgressBar { width: parent.width; value: Installer.fraction }
            Text {
                visible: view.stage === "getting"
                width: parent.width; wrapMode: Text.Wrap
                text: [Installer.timeLeft, qsTr("%1 opens when it’s here.").arg(view.name)].filter(s => s !== "").join(" ")
                color: view.c.muted
                font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }

        // It went wrong (no internet, Microsoft's server, a different file, no room)
        Rectangle {
            visible: (view.stage === "error" || view.stage === "ask") && Installer.error !== ""
            width: parent.width
            height: errText.implicitHeight + 20
            radius: view.c.square ? 0 : 8
            color: Look.mono ? view.c.bg : Look.alpha(Look.bad, Look.dark ? 0.12 : 0.07)
            border.width: Look.mono ? 2 : 1
            border.color: Look.mono ? Look.ink : Look.alpha(Look.bad, 0.4)
            PathIcon { x: 12; y: 11; size: 16; lineWidth: 2; path: Look.icons.warn; color: Look.bad }
            Text {
                id: errText
                x: 36; y: 10
                width: parent.width - 48
                wrapMode: Text.Wrap
                text: Installer.error
                color: view.c.text
                font.family: view.t.font; font.pixelSize: Theme.fs(12)
            }
        }

        // The terms: pressing Get it accepts them
        Text {
            visible: view.stage === "ask" || view.stage === "error"
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Pressing Get it from %1 means you accept %1’s licence terms for it.").arg(view.maker)
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(11)
        }

        Item {
            width: parent.width; height: 32
            Row {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                spacing: 8
                PushButton {
                    visible: view.stage === "ask" || view.stage === "error"
                    text: view.stage === "error" ? qsTr("Close") : qsTr("Not now")
                    onClicked: view.closeRequested()
                }
                PushButton {
                    visible: view.stage === "ask" || view.stage === "error"
                    primary: true
                    text: view.stage === "error" ? qsTr("Try again") : qsTr("Get it from %1").arg(view.maker)
                    onClicked: Installer.getPart()
                }
                PushButton {
                    visible: view.stage === "getting"
                    text: qsTr("Stop")
                    onClicked: Installer.stopPart()
                }
            }
        }
    }
}
