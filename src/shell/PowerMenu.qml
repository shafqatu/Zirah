import QtQuick
import QtQuick.Effects
import Zirah.Ui
import Zirah.Shell

// The power button's menu, the last thing on the top bar (the canvas board
// "Power menu"): who is signed in, then Lock and Sleep, which happen at once,
// and Log out, Restart and Shut down, which ask once (Overlay.qml) and then
// happen by themselves after a minute. While an update waits for a restart:
// "Update and restart" (with the power button's dot; the update service
// restarts the computer into it, updates.cpp), Restart (without the update,
// this once), "Update and shut down" and Shut down (without it). In Zirah for
// Mac, "Leave full screen" and "Pause Zirah" come after Log out. Arrow keys
// move, Enter picks. Trying Zirah from the install stick (the guest, no
// password): no Lock, and a reminder that nothing is kept. Lend it safely
// (lendshell.h): "Lend this computer…" between Log out and Restart, lit with
// the accent; on a lent desktop only Lock and Sleep (the borrower ends it with
// Give it back).
Item {
    id: menu
    readonly property var t: Theme.t
    readonly property bool square: t.popRadius === 0
    // A little wider while an update waits: "Without the update, this once" is
    // long in some languages
    width: SystemUpdates.ready ? 330 : canLend ? 328 : 300
    height: col.implicitHeight + 16
    focus: true
    property int current: -1
    readonly property bool guest: Shell.userName === "zirah-guest"
    readonly property bool lent: Lend.borrower
    readonly property bool canLend: !guest && !lent && !Lend.active

    readonly property var rows: lent ? [
        { label: qsTr("Lock"), hint: "Super+L", d: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3", act: () => Shell.lock() },
        { label: qsTr("Sleep"), hint: "", d: "M20 14.5A8 8 0 0 1 9.5 4a8 8 0 1 0 10.5 10.5z", act: () => Shell.suspend() }]
        : withLend((guest ? [] : [
        { label: qsTr("Lock"), hint: "Super+L", d: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3", act: () => Shell.lock() }]).concat([
        { label: qsTr("Sleep"), hint: "", d: "M20 14.5A8 8 0 0 1 9.5 4a8 8 0 1 0 10.5 10.5z", act: () => Shell.suspend() },
        { label: qsTr("Log out…"), hint: "", d: "M15 4h4v16h-4 M10 8l-4 4 4 4 M6 12h10", act: () => Shell.askPower("logout"), gap: true }
    ]).concat(
        // Zirah for Mac (maclink.h): the Mac window's own two, only there.
        // "Leave full screen" while the window fills the Mac's screen
        MacLink.onMac && MacLink.connected && MacLink.fullScreen
            ? [{ label: qsTr("Leave full screen"), hint: "⌃⌘F", d: "M9 4H4v5 M15 4h5v5 M9 20H4v-5 M15 20h5v-5", gap: true,
                 act: () => { Shell.closePanels(); MacLink.request("leaveFullScreen") } }] : [],
        MacLink.onMac && MacLink.connected
            ? [{ label: qsTr("Pause Zirah"), hint: "", d: "M8 5v14 M16 5v14", gap: !MacLink.fullScreen,
                 act: () => { Shell.closePanels(); MacLink.request("pause") } }] : [],
        // An update waits for a restart (updates.cpp; the board "UpdatesChoice"):
        // with the top bar's dot. Plain Restart and Shut down keep today's
        // version for the next start, this once; "Update and…" put it in.
        SystemUpdates.ready
            ? [{ label: qsTr("Update and restart"), sub: qsTr("Puts in Zirah %1").arg(SystemUpdates.readyVersion), hint: "",
                 d: "M12 3v10 M8 9l4 4 4-4 M4 15v4h16v-4", act: () => SystemUpdates.restartToUpdate(), dot: true },
               { label: qsTr("Restart…"), sub: qsTr("Without the update, this once"), hint: "", d: "M20 11a8 8 0 1 0-2.3 5.7 M20 5v6h-6",
                 act: () => SystemUpdates.powerWithout("restart") },
               { label: qsTr("Update and shut down…"), hint: "", d: "M12 3v8 M6.4 6.4a8 8 0 1 0 11.2 0", act: () => Shell.askPower("shutdown") },
               { label: qsTr("Shut down…"), sub: qsTr("Without the update, this once"), hint: "", d: "M12 3v8 M6.4 6.4a8 8 0 1 0 11.2 0",
                 act: () => SystemUpdates.powerWithout("shutdown") }]
            : [{ label: qsTr("Restart…"), hint: "", d: "M20 11a8 8 0 1 0-2.3 5.7 M20 5v6h-6", act: () => Shell.askPower("restart") },
               { label: qsTr("Shut down…"), hint: "", d: "M12 3v8 M6.4 6.4a8 8 0 1 0 11.2 0", act: () => Shell.askPower("shutdown") }]))
    // Lend this computer… after Log out, with a line before and after it
    function withLend(list) {
        if (!canLend) return list
        const at = list.findIndex(r => r.label === qsTr("Log out…")) + 1
        const lend = { label: qsTr("Lend this computer…"), sub: qsTr("Someone else uses it. Your things stay locked away."), hint: "", lend: true, gap: true,
                       d: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01",
                       act: () => { Shell.closePanels(); LendDesk.openSheet() } }
        const out = list.slice(0, at).concat([lend], list.slice(at))
        if (at + 1 < out.length) out[at + 1] = Object.assign({}, out[at + 1], { gap: true })
        return out
    }
    Keys.onDownPressed: current = (current + 1) % rows.length
    Keys.onUpPressed: current = (current + rows.length - 1) % rows.length
    Keys.onReturnPressed: if (current >= 0) rows[current].act()
    Keys.onEnterPressed: if (current >= 0) rows[current].act()
    Connections { target: Shell; function onOpenPanelChanged() { if (Shell.openPanel === "power") menu.current = -1 } }

    Column {
        id: col
        x: 8; y: 8
        width: parent.width - 16
        spacing: 2
        // Who is signed in, and across from them Zirah's crest, the shield
        // with the helmet, as big as their picture (the user, 28 Dec 2026:
        // "opposite to user, where the shutdown and restart buttons are").
        // It is still: no shine here. A long name is cut short with "…"
        // before it reaches the crest. Read from the right (Urdu, Arabic)
        // the row turns round: the person at the right, the crest at the left
        Row {
            width: parent.width
            spacing: 12
            leftPadding: 8; rightPadding: 8; topPadding: 6; bottomPadding: 10
            Avatar {
                id: avatar
                anchors.verticalCenter: parent.verticalCenter
                size: 40
                name: Shell.fullName || Shell.userName
                radius: menu.square ? 0 : 20
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - parent.leftPadding - parent.rightPadding - avatar.width - crest.width - 2 * parent.spacing
                spacing: 2
                Text { width: parent.width; elide: Text.ElideRight
                       text: Shell.fullName || Shell.userName; color: menu.t.text; font.family: menu.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text { width: parent.width; elide: Text.ElideRight
                       text: menu.lent ? qsTr("Lent to you by %1").arg(Lend.ownerFirst)
                           : menu.guest ? qsTr("Trying Zirah · nothing is kept")
                           : Shell.userName + " · " + (Shell.isAdmin ? qsTr("administrator") : qsTr("standard account"))
                       color: menu.t.muted; font.family: menu.t.font; font.pixelSize: Theme.fs(12) }
            }
            // F, the crest (branding/mark.py), drawn from its SVG at the
            // screen's own pixels (Qt multiplies sourceSize by the scale), so
            // it stays sharp at 1.25, 1.5 or 2.25
            Image {
                id: crest
                anchors.verticalCenter: parent.verticalCenter
                width: avatar.width; height: avatar.width
                source: "file:///usr/share/zirah/zirah-crest.svg"
                sourceSize: Qt.size(width, height)
                smooth: true
                Accessible.ignored: true
                // Mono is black and white: the crest too, as app icons are
                // there (AppIcon.qml). Drawn without a graphics chip, effects
                // leave nothing at all: its own colours then
                layer.enabled: menu.t.style === "mono" && GraphicsInfo.api !== GraphicsInfo.Software
                layer.effect: MultiEffect { saturation: -1; contrast: 0.55 }
            }
        }
        Rectangle { width: parent.width - 8; x: 4; height: 1; color: menu.t.divider }
        Repeater {
            model: menu.rows
            delegate: Column {
                id: row
                required property var modelData
                required property int index
                width: col.width
                Rectangle { visible: row.modelData.gap === true; width: parent.width - 8; x: 4; height: 1; color: menu.t.divider }
                Item { visible: row.modelData.gap === true; width: 1; height: 4 }
                Rectangle {
                    id: rowBg
                    width: parent.width; height: lend ? Math.max(46, rowWords.implicitHeight + 16) : row.modelData.sub ? 46 : 34
                    radius: menu.square ? 0 : 6
                    // (Lend this computer…: lit with the accent's tint all the time; Mono: inverted)
                    readonly property bool lend: row.modelData.lend === true
                    readonly property bool lit: mouse.containsMouse || menu.current === row.index || (lend && menu.t.style === "mono")
                    color: lend && menu.t.style !== "mono" ? Qt.alpha(menu.t.accent, (menu.t.dark ? 0.28 : 0.14) + (mouse.containsMouse || menu.current === row.index ? 0.08 : 0))
                         : lit ? (menu.t.style === "mono" ? menu.t.text : menu.t.hover) : "transparent"
                    Accessible.role: Accessible.MenuItem
                    Accessible.name: row.modelData.label
                    Row {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        spacing: 12
                        PathIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 17
                            color: rowBg.lit && menu.t.style === "mono" ? menu.t.popSolid : menu.t.text
                            path: row.modelData.d
                        }
                        Column {
                        id: rowWords
                        anchors.verticalCenter: parent.verticalCenter
                        // Room for the shortcut only where a row has one (and for the New pill)
                        readonly property real room: col.width - (row.modelData.hint ? 120 : rowBg.lend ? 52 + newPill.width + 10 : 52)
                        width: room
                        Text {
                            id: rowLabel
                            width: parent.room
                            text: row.modelData.label
                            color: rowBg.lit && menu.t.style === "mono" ? menu.t.popSolid : menu.t.text
                            font.family: menu.t.font; font.pixelSize: Theme.fs(13); font.weight: row.modelData.dot === true || rowBg.lend ? Font.DemiBold : Font.Medium
                            // The update's dot, as on the power button
                            Rectangle {
                                visible: row.modelData.dot === true
                                x: Math.min(rowLabel.contentWidth, rowLabel.width) + 7
                                anchors.verticalCenter: parent.verticalCenter
                                width: 7; height: 7
                                radius: menu.square || menu.t.style === "mono" ? 1 : 3.5
                                color: menu.t.style === "mono" ? (rowBg.lit ? menu.t.popSolid : menu.t.text) : "#F59E0B"
                            }
                        }
                        // "Puts in Zirah 0.9.7", "Without the update, this once"
                        Text {
                            visible: !!row.modelData.sub
                            width: parent.room
                            elide: rowBg.lend ? Text.ElideNone : Text.ElideRight
                            wrapMode: rowBg.lend ? Text.Wrap : Text.NoWrap
                            text: row.modelData.sub || ""
                            color: rowBg.lit && menu.t.style === "mono" ? menu.t.popSolid : menu.t.muted
                            font.family: menu.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.modelData.hint
                            color: menu.t.muted; opacity: 0.8
                            font.family: menu.t.font; font.pixelSize: Theme.fs(12)
                        }
                        LendPill { id: newPill; visible: rowBg.lend; anchors.verticalCenter: parent.verticalCenter; tone: "info"; text: qsTr("New") }
                    }
                    MouseArea {
                        id: mouse
                        // Over the gaps between rows too, so no click falls between
                        anchors.fill: parent
                        anchors.topMargin: -1; anchors.bottomMargin: -1
                        hoverEnabled: true
                        onClicked: row.modelData.act()
                    }
                }
            }
        }
    }
}
