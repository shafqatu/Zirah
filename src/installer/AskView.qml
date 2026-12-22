import QtQuick
import Zirah.Ui
import Zirah.Installer

// The one question: who made it (Zirah can't check), what it can reach from
// inside its box, and the administrator's password, which the shell asks for
// next. An .rpm whose Fedora box isn't made yet asks once with the box's
// download size. What it says it can reach is what the box really gives.
FocusScope {
    id: view
    required property var info
    property var box: ({})
    signal cancelRequested()
    signal installRequested()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string name: info.name || ""
    readonly property string kind: info.kind || ""
    readonly property bool checked: info.checked === true
    readonly property bool can: checked && info.canInstall === true
    readonly property bool boxed: kind === "deb" || kind === "rpm" || kind === "appimage"
    // An .rpm and no Fedora box yet: the box is the question
    readonly property bool newFedora: kind === "rpm" && box.here === false
    readonly property bool newBox: boxed && box.here === false
    readonly property bool busy: Installer.state === "busy"
    readonly property string who: Installer.userName || qsTr("you")
    implicitHeight: col.implicitHeight + 20 + 16
    focus: true
    Keys.onEscapePressed: if (!busy) view.cancelRequested()
    Keys.onReturnPressed: installButton.clicked()
    Keys.onEnterPressed: installButton.clicked()

    Column {
        id: col
        x: 22; y: 20
        width: parent.width - 44
        spacing: 12

        Header {
            width: parent.width
            icon: view.info.icon || ""
            title: !view.checked ? qsTr("Looking at %1…").arg(view.name)
                 : !view.can ? qsTr("%1 can’t be installed").arg(view.name)
                 : view.newFedora ? qsTr("%1 is made for Fedora").arg(view.name)
                 : qsTr("Install %1?").arg(view.name)
            subtitle: [view.name + (view.info.version ? " " + view.info.version : ""), view.info.sizeText || "",
                       view.boxed && !view.newFedora ? qsTr("into the %1").arg(view.box.title || "") : ""].filter(s => s !== "").join(" · ")
        }

        // Why not, in plain words (a package Zirah can't read, or made for another computer)
        Text {
            visible: view.checked && !view.can
            width: parent.width; wrapMode: Text.Wrap
            text: view.info.reason || ""
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(13)
        }

        // A Fedora box first: what it is, and its size
        Text {
            visible: view.can && view.newFedora
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Zirah can run it in a Fedora box: another Linux, walled like the Debian apps box. The box is made once, then other Fedora apps go in it too.")
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Row {
            visible: view.can && view.newFedora
            width: parent.width
            spacing: 10
            Repeater {
                model: [{ letter: "D", hue: "#BE123C", name: qsTr("Debian apps box"),
                          sub: view.box.debianHere ? ((view.box.debianApps || 0) === 1 ? qsTr("Made %1 · 1 app in it").arg(view.box.debianMade || "") : qsTr("Made %1 · %2 apps in it").arg(view.box.debianMade || "").arg(view.box.debianApps || 0)) : qsTr("For .deb apps"),
                          chip: view.box.debianHere ? qsTr("Here already") : qsTr("Not made yet"), good: view.box.debianHere === true, fresh: false },
                        { letter: "F", hue: "#2563EB", name: qsTr("Fedora box"), sub: qsTr("%1, walled the same way, for .rpm apps").arg(view.box.os || "Fedora"),
                          chip: view.box.sizeText ? qsTr("Downloads %1, once").arg(view.box.sizeText) : qsTr("Downloads once"), good: false, fresh: true }]
                delegate: Rectangle {
                    id: bx
                    required property var modelData
                    readonly property var tone: Look.hue(modelData.hue)
                    width: (parent.width - 10) / 2; height: 112
                    radius: view.c.square ? 0 : 10
                    color: modelData.fresh ? tone.bg : view.c.card
                    border.width: modelData.fresh ? 1.5 : 1
                    border.color: modelData.fresh ? tone.border : view.c.cardBorder
                    Column {
                        anchors.centerIn: parent
                        width: parent.width - 20
                        spacing: 4
                        BoxTag { anchors.horizontalCenter: parent.horizontalCenter; size: 26; letter: bx.modelData.letter; hue: bx.modelData.hue }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: bx.modelData.name; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: bx.modelData.sub; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: chipText.implicitWidth + 14; height: 18
                            radius: view.c.square ? 0 : 9
                            color: Look.mono ? view.c.bg : bx.modelData.good ? Look.alpha(Look.ok, 0.14) : Look.amber.bg
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            Text { id: chipText; anchors.centerIn: parent; text: bx.modelData.chip; color: bx.modelData.good ? Look.ok : Look.amber.ink; font.family: view.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                        }
                    }
                }
            }
        }

        // Who made it
        Rectangle {
            visible: view.can
            width: parent.width
            height: warnText.implicitHeight + 18
            radius: view.c.square ? 0 : 8
            color: Look.amber.bg
            border.width: 1; border.color: Look.amber.border
            PathIcon { x: 12; y: 10; size: 17; lineWidth: 2; path: Look.icons.warn; color: Look.amber.ink }
            Text {
                id: warnText
                x: 38; y: 9
                width: parent.width - 50
                wrapMode: Text.Wrap
                textFormat: Text.StyledText
                lineHeight: 1.12
                text: qsTr("<b>Zirah hasn’t checked who made %1.</b> Install it only if you trust where you downloaded it.").arg(view.name)
                color: Look.amber.text
                font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
        // Where it came from, to help with that
        OriginLine { visible: view.can && (Installer.origin.line || "") !== "" }

        // What it can reach, from inside the box
        Text {
            visible: view.can && view.boxed && !view.newFedora
            text: qsTr("What %1 can reach").arg(view.name)
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        WallsDiagram {
            visible: view.can && view.boxed && !view.newFedora
            width: parent.width
            height: implicitHeight
            icon: view.info.icon || ""
            letter: view.box.letter || "D"
            hue: view.box.hue || "#BE123C"
            boxName: view.box.title || ""
            inside: qsTr("with %1").arg(view.box.os || "")
            reach: [{ title: qsTr("Visible folders"), sub: qsTr("Desktop, Documents…") },
                    { title: qsTr("The internet"), sub: qsTr("Through the firewall") },
                    { title: qsTr("Windows, sound"), sub: view.box.mic === false ? qsTr("Mic and camera off") : qsTr("Mic and camera too") }]
            walled: [{ title: qsTr("Hidden settings"), sub: qsTr("Your dotfiles") },
                     { title: qsTr("Other apps’ data"), sub: qsTr("Walled off") },
                     { title: qsTr("The system"), sub: qsTr("Sealed, read-only") }]
        }

        // For whom, and the box's download when it's made now
        TickRow {
            visible: view.can && view.boxed
            path: Look.icons.info; ink: view.c.muted; fontSize: 11.5
            text: view.newFedora ? qsTr("For %1 only. Zirah asked for the size first; nothing has downloaded yet.").arg(view.who)
                : view.newBox ? qsTr("For %1 only: each account has its own %2. It’s made now, the first time (%3).").arg(view.who).arg(view.box.title || "").arg(view.box.sizeText || qsTr("a download"))
                : qsTr("For %1 only: each account has its own %2.").arg(view.who).arg(view.box.title || "")
        }
        TickRow {
            visible: view.can && view.newBox && (view.box.metered || "") !== ""
            path: Look.icons.warn; ink: Look.amber.ink; fontSize: 11.5
            text: qsTr("%1 is metered: making the box downloads %2.").arg(view.box.metered || "").arg(view.box.sizeText || qsTr("its system"))
        }

        // The administrator's password, asked next by the shell
        Rectangle {
            visible: view.can && view.boxed
            width: parent.width
            height: 34
            radius: view.c.fieldRadius
            color: view.c.fieldBg
            border.width: 1; border.color: view.c.fieldBorder
            PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; path: Look.icons.lock; color: view.c.text }
            Text {
                x: 33; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 43; elide: Text.ElideRight
                text: qsTr("Administrator’s password · asked next")
                color: view.c.muted
                font.family: view.t.font; font.pixelSize: Theme.fs(12)
            }
        }

        Text {
            visible: Installer.error !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: Installer.error
            color: view.c.bad
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }

        // "Checking it for known viruses…" when Install came first: it goes on by itself
        // (asked of the line itself: "(Installer.virus || {}).waiting" here crashed, compiled wrongly by Qt 6.8)
        VirusLine { id: checking; visible: checking.v.waiting === true; width: parent.width }

        Item {
            width: parent.width; height: 32
            Row {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                spacing: 8
                PushButton {
                    text: view.checked && !view.can ? qsTr("Close") : view.newFedora ? qsTr("Not now") : qsTr("Cancel")
                    onClicked: view.cancelRequested()
                }
                PushButton {
                    id: installButton
                    visible: !view.checked || view.can
                    text: view.newFedora ? qsTr("Make the box and install") : qsTr("Install")
                    primary: true
                    enabled: view.can && !view.busy
                    onClicked: if (enabled) view.installRequested()
                }
            }
        }
    }
}
