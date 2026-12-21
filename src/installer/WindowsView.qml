import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Installer

// A Windows program's card: the program as itself (its own icon, name, maker
// and version, read from the file), who signed it, and what fits it as
// cards to pick from: Install (an installer: it runs in a C: drive of its
// own, its apps go into Applications), Keep as an app (a program that needs
// no installing) or Open just this once (in a locker that sees only this file
// and is thrown away when it closes: src/once). Install and Keep ask for an
// administrator's password next; just this once doesn't. An unsigned program gets
// a calm line, not a warning screen.
FocusScope {
    id: view
    required property var info
    signal closeRequested()
    signal runRequested(string choice)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string name: info.name || ""
    readonly property var w: info.windows || ({})
    readonly property bool checked: info.checked === true
    readonly property bool can: checked && info.canInstall === true
    readonly property var choices: w.choices || []
    property string picked: ""
    readonly property string choice: picked !== "" && choices.indexOf(picked) >= 0 ? picked : (w.choice || (choices.length ? choices[0] : ""))
    readonly property var sig: w.signed || ({})
    readonly property string sigState: !checked ? "" : (sig.state || "none")
    readonly property bool installer: ["inno", "nsis", "msi", "installshield", "squirrel", "wix", "7zip"].indexOf(w.installer || "") >= 0
                                      || (w.installer === "unknown" && w.setupLike === true)
    readonly property var shortcut: w.shortcut || ({})
    readonly property string exeName: (shortcut.target || "").split("\\").pop()
    implicitHeight: col.implicitHeight + 22 + 18
    focus: true
    Keys.onReturnPressed: view.go()
    Keys.onEnterPressed: view.go()
    Keys.onEscapePressed: view.closeRequested()
    Keys.onLeftPressed: view.step(-1)
    Keys.onRightPressed: view.step(1)

    function go() { if (view.can && view.choice !== "") view.runRequested(view.choice) }
    function step(d) {
        const i = view.choices.indexOf(view.choice)
        if (i >= 0 && view.choices.length > 1) view.picked = view.choices[(i + d + view.choices.length) % view.choices.length]
    }

    // What each choice says, and what it asks
    readonly property var cards: ({
        install: { d: Look.icons.down, title: qsTr("Install"), text: qsTr("Runs its installer in a C: drive of its own, then puts its apps in Applications."), pass: true },
        keep: { d: Look.icons.apps, title: qsTr("Keep as an app"), text: qsTr("Copies it into a drive of its own and puts it in Applications, search and the dock."), pass: true },
        once: { d: Look.icons.hourglass, title: qsTr("Open just this once"), text: qsTr("In a locker of its own: no internet, no other files of yours. Gone when you close it."), pass: false },
        start: { d: Look.icons.arrow, title: qsTr("Open once"), text: qsTr("Runs it now. Nothing stays when it closes."), pass: false },
        run: { d: Look.icons.window, title: qsTr("Open %1").arg((w.shortcutApp || {}).name || view.exeName), text: qsTr("It’s installed here: the shortcut opens it."), pass: false }
    })
    readonly property string kindLine: {
        const bits = view.info.windows && view.w.bits ? (view.w.bits === 64 ? qsTr("64-bit") : qsTr("32-bit")) : ""
        if (view.w.kind === "lnk") return qsTr("Windows shortcut")
        if (view.w.kind === "bat") return qsTr("Windows batch file")
        return [view.installer ? qsTr("Windows installer") : qsTr("Windows program"), bits].filter(s => s !== "").join(", ")
    }

    Column {
        id: col
        x: 26; y: 22
        width: parent.width - 52
        spacing: 4

        // The program itself, on a soft tile, and what it is
        Item {
            width: parent.width; height: 112
            Rectangle {
                id: tile
                anchors.horizontalCenter: parent.horizontalCenter
                width: 108; height: 108
                radius: view.c.square ? 0 : 24
                color: Look.mono ? Look.paper : view.t.dark ? Qt.rgba(1, 1, 1, 0.06) : Look.alpha(view.c.accent, 0.07)
                border.width: 1; border.color: Look.mono ? Look.ink : view.c.cardBorder
                PackageIcon { anchors.centerIn: parent; size: 84; source: view.info.icon || "" }
                // Who signed it, as a seal on the corner
                Rectangle {
                    visible: view.sigState === "good"
                    x: parent.width - 26; y: parent.height - 26
                    width: 30; height: 30; radius: view.c.square ? 0 : 15
                    color: Look.mono ? Look.paper : Look.okFill
                    border.width: 2; border.color: Look.mono ? Look.ink : view.c.bg
                    PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2.6; path: Look.icons.check; color: Look.mono ? Look.ink : "#FFFFFF" }
                }
            }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: view.name
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: [view.info.publisher || "", view.info.version ? qsTr("Version %1").arg(view.info.version) : "", view.info.sizeText || ""]
                  .filter(s => s !== "").join(" · ")
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }
        // What kind of Windows program, as a chip
        Item {
            width: parent.width; height: 26
            Rectangle {
                anchors.centerIn: parent
                width: kindRow.implicitWidth + 16; height: 20
                radius: view.c.square ? 0 : 10
                color: Look.accentSoft
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                Row {
                    id: kindRow
                    anchors.centerIn: parent
                    spacing: 5
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.2; path: Look.icons.window; color: Look.accent }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: view.kindLine
                        color: Look.mono ? Look.ink : Look.accent
                        font.family: view.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    }
                }
            }
        }

        Item { width: 1; height: 4 }
        // Who made it: a green seal, a calm amber line, or a quiet one when it can't be checked here
        Item {
            width: parent.width
            height: sigText.implicitHeight
            Row {
                x: Math.max(0, (parent.width - width) / 2)
                width: Math.min(parent.width, sigIcon.width + 7 + sigText.implicitWidth)
                spacing: 7
                PathIcon {
                    id: sigIcon
                    y: 1
                    size: 14; lineWidth: 2.2
                    path: view.sigState === "good" ? Look.icons.shield : view.sigState === "none" ? Look.icons.warn : Look.icons.info
                    color: view.sigState === "good" ? Look.ok : view.sigState === "none" ? Look.amber.ink : view.c.muted
                }
                Text {
                    id: sigText
                    width: Math.min(implicitWidth, view.width - 52 - sigIcon.width - 7)
                    wrapMode: Text.Wrap
                    text: view.sigState === "" ? qsTr("Checking who made it…")
                        : view.sigState === "good" ? qsTr("Signed by %1").arg(view.sig.signer || view.info.publisher || "")
                        : view.sigState === "unknown" ? (view.sig.signer ? qsTr("Signed by %1, but Zirah can’t check that signature here").arg(view.sig.signer)
                                                                         : qsTr("Signed, but Zirah can’t check that signature here"))
                        : view.w.kind === "lnk" || view.w.kind === "bat" ? qsTr("Not signed: Zirah can’t tell who made it")
                        : qsTr("Not signed: Zirah can’t tell who made it. Use it only if you trust where it came from.")
                    color: view.sigState === "none" ? (Look.mono ? Look.ink : Look.amber.ink) : view.sigState === "good" ? Look.ok : view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: view.sigState === "good" ? Font.DemiBold : Font.Normal
                }
            }
        }
        // Where it came from (Downloads' and browsers' marks)
        Item { width: 1; height: 2 }
        OriginLine { centered: true }
        Item { visible: virusLine.visible; width: 1; height: 4 }
        VirusLine { id: virusLine }

        // A shortcut: which program it opens
        Rectangle {
            visible: view.w.kind === "lnk"
            width: parent.width
            height: lnkCol.implicitHeight + 18
            radius: view.c.square ? 0 : 8
            color: view.c.card
            border.width: 1; border.color: view.c.cardBorder
            Column {
                id: lnkCol
                x: 12; y: 9
                width: parent.width - 24
                spacing: 2
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: view.exeName ? qsTr("It opens %1").arg(view.exeName) : qsTr("It doesn’t say which program it opens")
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
                Text {
                    visible: (view.shortcut.target || "") !== ""
                    width: parent.width; wrapMode: Text.WrapAnywhere
                    text: (view.shortcut.target || "") + (view.shortcut.arguments ? " " + view.shortcut.arguments : "")
                    color: view.c.muted
                    font.family: Theme.monoFont || view.t.font; font.pixelSize: Theme.fs(11)
                }
                Text {
                    visible: view.checked && view.choices.length === 0
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("That program isn’t on this computer. Install it first; then its shortcut opens it.")
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }

        Item { width: 1; height: 10 }
        // The choices
        Row {
            id: cardsRow
            visible: view.choices.length > 0
            width: parent.width
            spacing: 10
            readonly property real cardW: (width - spacing * (view.choices.length - 1)) / Math.max(1, view.choices.length)
            readonly property real cardH: {
                let h = 0
                for (let i = 0; i < cardsRepeater.count; ++i) h = Math.max(h, cardsRepeater.itemAt(i) ? cardsRepeater.itemAt(i).need : 0)
                return Math.max(96, h)
            }
            Repeater {
                id: cardsRepeater
                model: view.choices
                delegate: Rectangle {
                    id: card
                    required property string modelData
                    readonly property var info: view.cards[modelData] || ({})
                    readonly property bool on: view.choice === modelData
                    readonly property real need: cardCol.implicitHeight + 22
                    width: cardsRow.cardW; height: cardsRow.cardH
                    radius: view.c.square ? 0 : 10
                    color: on ? Look.accentSoft : view.c.card
                    border.width: on ? 1.5 : 1; border.color: on ? Look.ring : view.c.cardBorder
                    opacity: view.can ? 1 : 0.6
                    Column {
                        id: cardCol
                        x: 12; y: 11
                        width: parent.width - 24
                        spacing: 4
                        Row {
                            spacing: 8
                            Rectangle {
                                width: 26; height: 26; radius: view.c.square ? 0 : 7
                                color: Look.mono ? Look.paper : card.on ? Look.alpha(Look.accent, 0.16) : Look.alpha(view.c.muted, 0.12)
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2.2; path: card.info.d || Look.icons.window; color: card.on ? Look.accent : view.c.muted }
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: cardCol.width - 34; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                                text: card.info.title || ""
                                color: view.c.text
                                font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                            }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: card.info.text || ""
                            color: view.c.muted
                            font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                        SuggestedChip { visible: card.modelData === "once" && Installer.onceSuggested }
                        Row {
                            spacing: 5
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.2; path: card.info.pass ? Look.icons.lock : Look.icons.check; color: card.info.pass ? view.c.muted : Look.ok }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: card.info.pass ? qsTr("Administrator’s password") : qsTr("No password")
                                color: card.info.pass ? view.c.muted : Look.ok
                                font.family: view.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Medium
                            }
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: view.can
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { view.picked = card.modelData; view.forceActiveFocus() }
                        onDoubleClicked: { view.picked = card.modelData; view.go() }
                    }
                    Accessible.role: Accessible.RadioButton
                    Accessible.checked: on
                    Accessible.name: info.title || ""
                    Accessible.description: info.text || ""
                }
            }
        }
        // What it can reach: the walls, in one line
        Item { width: 1; height: 8 }
        TickRow {
            visible: view.choices.length > 0 && view.choice !== "run"
            path: Look.icons.shield; ink: view.c.muted; fontSize: 11.5
            text: view.choice === "once" ? qsTr("Walled: it sees only this file. What it makes is offered to you when it closes.")
                : view.choice === "start" ? qsTr("Walled: it sees your visible folders, never your hidden settings or other apps.")
                                         : qsTr("Walled in its own C: drive: it sees your visible folders, never your hidden settings or other apps. Only for %1.").arg(Installer.userName || qsTr("you"))
        }
        Text {
            visible: Installer.error !== ""
            width: parent.width
            topPadding: 6
            wrapMode: Text.Wrap
            text: Installer.error
            color: view.c.bad
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }
        Item { width: 1; height: 12 }
        Item {
            width: parent.width; height: 30
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton { text: qsTr("Close"); onClicked: view.closeRequested() }
                PushButton {
                    visible: view.choices.length > 0 || !view.checked
                    text: !view.checked ? qsTr("Looking at it…") : view.choice !== "once" && Installer.virus.waiting === true ? qsTr("Checking it first…") : (view.cards[view.choice] || {}).title || qsTr("Open")
                    primary: true
                    enabled: view.can && view.choice !== "" && !(view.choice !== "once" && Installer.virus.waiting === true)
                    onClicked: view.go()
                }
            }
        }
    }
}
