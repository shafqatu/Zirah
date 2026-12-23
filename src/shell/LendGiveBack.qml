import QtQuick
import Zirah.Ui
import Zirah.Shell

// Give the computer back to Sam? (the board LendBack, step Give it back): the
// borrower's things, each copied to a stick when ticked, and what happens next.
// Nothing is thrown away here: only the owner decides, after their password.
// With more than one stick plugged in, the stick's name opens a menu of them
// with the room left on each (as Files' LentBar does).
Item {
    id: give
    property ContextMenu menu: null
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string owner: Lend.ownerFirst
    // A Partner's desktop kept for next time: nothing of it goes, it waits locked
    readonly property bool kept: String(Lend.status.space || "") === "kept"
    // The stick picked (by its place), else the first: mounted and writable ones only (lendshell.cpp)
    property string stickPath: ""
    readonly property var stick: {
        const all = LendDesk.sticks
        for (const s of all) if (s.path === stickPath) return s
        return all.length > 0 ? all[0] : null
    }
    readonly property bool manySticks: LendDesk.sticks.length > 1
    readonly property int copiedCount: LendDesk.copiedPaths.length
    height: col.implicitHeight + 44
    focus: true
    Keys.onEscapePressed: LendDesk.closeFace()

    function copy(path) {
        if (!stick || LendDesk.copiedPaths.indexOf(path) >= 0) return
        LendDesk.copyToStick([path], stick.path)
    }
    property var asked: []                  // the sticks the menu offered
    property bool asking: false
    function openSticks() {
        if (!menu || !manySticks || LendDesk.copying) return
        asked = LendDesk.sticks
        const p = stickName.mapToItem(menu, 0, stickName.height + 4)
        menu.menuWidth = Math.max(220, stickName.width)
        asking = true
        menu.openAt(p.x, p.y, asked.map((d, i) => ({ id: "stick:" + i, label: d.name, checked: give.stick !== null && d.path === give.stick.path,
                                                     detail: Number(d.free) > 0 ? qsTr("%1 free").arg(LendDesk.sizeText(d.free)) : "" })), false)
    }
    Connections {
        target: give.menu
        enabled: give.asking
        function onChosen(id) {
            give.asking = false
            const d = give.asked[Number(String(id).replace(/^stick:/, ""))]
            if (d) give.stickPath = d.path
        }
        function onClosed() { Qt.callLater(() => give.asking = false) }
    }
    Connections { target: LendDesk; function onSticksMenuWanted() { give.openSticks() } }

    component Label: Text {
        color: Theme.c.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
        font.letterSpacing: 0.77; font.capitalization: Font.AllUppercase
        elide: Text.ElideRight
    }
    component Happens: Row {
        id: hp
        property string icon: ""
        property string text: ""
        spacing: 9
        PathIcon { size: 14; lineWidth: 2; color: Theme.c.muted; path: hp.icon; y: 2 }
        Text {
            width: hp.width - 23
            wrapMode: Text.Wrap
            text: hp.text
            color: Theme.c.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    Glass { anchors.fill: parent; kind: "menu"; radius: LendLook.sheetRadius }

    Column {
        id: col
        x: 24; y: 22
        width: parent.width - 48
        spacing: 16

        Row {
            spacing: 14
            LendKeyBadge { size: 46; anchors.verticalCenter: parent.verticalCenter }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: col.width - 60
                spacing: 3
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Give the computer back to %1?").arg(give.owner)
                    color: Theme.c.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: give.kept ? qsTr("Your desktop stays as it is for next time. Then the computer goes back to %1’s lock screen.").arg(give.owner)
                                    : qsTr("Copy anything you want to keep first. Then the computer goes back to %1’s lock screen.").arg(give.owner)
                    color: Theme.c.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                }
            }
        }

        Row {
            width: parent.width
            spacing: 18
            Column {
                id: left
                width: parent.width - 300 - 18
                spacing: 10
                Label { text: qsTr("Your things") }
                Text {
                    visible: LendDesk.things.length === 0
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Nothing saved yet.")
                    color: Theme.c.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Flickable {
                    visible: LendDesk.things.length > 0
                    width: parent.width
                    height: Math.min(LendDesk.things.length, 6) * 35
                    contentHeight: thingRows.implicitHeight
                    interactive: contentHeight > height
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    Column {
                        id: thingRows
                        width: parent.width
                        Repeater {
                            model: LendDesk.things
                            delegate: Item {
                                id: thing
                                required property var modelData
                                readonly property bool copied: LendDesk.copiedPaths.indexOf(modelData.path) >= 0
                                width: thingRows.width
                                height: 35
                                LendCheckBox {
                                    anchors.verticalCenter: parent.verticalCenter
                                    // (a copied one stays ticked, as drawn; ticking copies it at once)
                                    checked: thing.copied
                                    enabled: thing.copied || (give.stick !== null && !LendDesk.copying)
                                    name: thing.modelData.name
                                    onToggled: (on) => { if (on && !thing.copied) give.copy(thing.modelData.path) }
                                }
                                PathIcon {
                                    x: 28
                                    anchors.verticalCenter: parent.verticalCenter
                                    size: 15; lineWidth: 2
                                    color: Theme.c.muted
                                    path: thing.modelData.folder ? LendLook.folderPath : LendLook.docPath
                                }
                                Text {
                                    x: 54
                                    width: parent.width - x - sizeLabel.width - 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    elide: Text.ElideMiddle
                                    text: thing.modelData.name
                                    color: Theme.c.text
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                                }
                                Text {
                                    id: sizeLabel
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: LendDesk.sizeText(thing.modelData.bytes)
                                    color: Theme.c.muted
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                                }
                                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.c.divider }
                            }
                        }
                    }
                }
                // The stick they copy to
                LendCard {
                    width: parent.width
                    padX: 12; padY: 12
                    spacing: 10
                    Item {
                        width: parent.width
                        height: 36
                        FxIcon { id: stickIcon; size: 34; iconId: "files"; anchors.verticalCenter: parent.verticalCenter }
                        Column {
                            x: 46
                            width: parent.width - x - copiedPill.width - 10
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 1
                            // (more than one stick: the name opens the menu of them)
                            Item {
                                id: stickName
                                width: Math.min(parent.width, nameText.implicitWidth + (give.manySticks ? 22 : 0))
                                height: nameText.implicitHeight
                                Accessible.role: give.manySticks ? Accessible.ComboBox : Accessible.StaticText
                                Accessible.name: nameText.text
                                Accessible.onPressAction: give.openSticks()
                                activeFocusOnTab: give.manySticks
                                Keys.onSpacePressed: give.openSticks()
                                Keys.onReturnPressed: give.openSticks()
                                Rectangle {
                                    visible: give.manySticks && (nameMouse.containsMouse || stickName.activeFocus)
                                    x: -5; y: -2; width: parent.width + 8; height: parent.height + 4
                                    radius: LendLook.square ? 0 : 5
                                    color: LendLook.mono ? "transparent" : Theme.c.hover
                                    border.width: LendLook.mono || stickName.activeFocus ? 1 : 0
                                    border.color: stickName.activeFocus ? Theme.c.accent : LendLook.pen
                                }
                                Text {
                                    id: nameText
                                    width: Math.min(implicitWidth, stickName.parent.width - (give.manySticks ? 22 : 0))
                                    elide: Text.ElideRight
                                    text: give.stick ? (Number(give.stick.bytes) > 0 ? qsTr("%1 · %2").arg(give.stick.name).arg(LendDesk.sizeText(give.stick.bytes)) : give.stick.name)
                                                     : qsTr("No stick plugged in")
                                    color: Theme.c.text
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
                                }
                                PathIcon {
                                    visible: give.manySticks
                                    x: nameText.width + 6
                                    anchors.verticalCenter: nameText.verticalCenter
                                    size: 12; lineWidth: 2.2
                                    color: Theme.c.muted
                                    path: "M6 9l6 6 6-6"
                                }
                                MouseArea {
                                    id: nameMouse
                                    anchors.fill: parent
                                    enabled: give.manySticks && !LendDesk.copying
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: give.openSticks()
                                }
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: LendDesk.copyProblem !== "" ? LendDesk.copyProblem
                                    : give.manySticks ? (Number(give.stick.free) > 0 ? qsTr("%1 free · one of %2 sticks plugged in").arg(LendDesk.sizeText(give.stick.free)).arg(LendDesk.sticks.length)
                                                                                     : qsTr("One of %1 sticks plugged in").arg(LendDesk.sticks.length))
                                    : give.stick ? qsTr("Allowed by you for this lending") : qsTr("Plug in a USB stick, allow it, then tick what to copy.")
                                color: LendDesk.copyProblem !== "" ? LendLook.tone("bad").ink : Theme.c.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        LendPill {
                            id: copiedPill
                            visible: give.copiedCount > 0 || LendDesk.copying
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            tone: LendDesk.copying ? "info" : "ok"
                            icon: LendDesk.copying ? "" : LendLook.checkPath
                            text: LendDesk.copying ? qsTr("Copying…") : qsTr("%1 copied").arg(give.copiedCount)
                        }
                    }
                    Rectangle {
                        visible: give.stick !== null && (give.copiedCount > 0 || LendDesk.copying)
                        width: parent.width; height: 6
                        radius: LendLook.square ? 0 : 3
                        color: LendLook.track
                        Rectangle {
                            height: parent.height
                            radius: parent.radius
                            width: parent.width * (LendDesk.copying ? LendDesk.copyProgress : 1)
                            color: LendLook.mono ? LendLook.pen : LendLook.tone("ok").fill
                        }
                    }
                }
            }
            LendCard {
                width: 300
                padX: 16; padY: 14
                spacing: 10
                Label { text: qsTr("What happens") }
                Happens { visible: !give.kept; width: parent.width; icon: LendLook.globePath; text: qsTr("The browser forgets your sign-ins, history and passwords.") }
                Happens { visible: !give.kept; width: parent.width; icon: LendLook.boxPath; text: qsTr("Apps you installed go with your space.") }
                Happens { visible: !give.kept; width: parent.width; icon: LendLook.keyPath; text: qsTr("%1 signs in, then keeps your things as a folder for you or throws them away.").arg(give.owner) }
                Happens { visible: give.kept; width: parent.width; icon: LendLook.lockPath; text: qsTr("Your apps, files, sign-ins and settings stay, locked with a key of their own.") }
                Happens { visible: give.kept; width: parent.width; icon: LendLook.clockPath; text: qsTr("They wait until %1 lends you the computer again.").arg(give.owner) }
                Happens { visible: give.kept; width: parent.width; icon: LendLook.trashPath; text: qsTr("In Control Panel, %1 can only remove the whole desktop.").arg(give.owner) }
            }
        }

        Text {
            visible: Lend.problem !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: Lend.problem
            color: LendLook.tone("bad").ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }

        Item {
            width: parent.width; height: 32
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                PushButton { text: qsTr("Not yet"); onClicked: LendDesk.closeFace() }
                PushButton {
                    primary: true
                    enabled: !LendDesk.copying && !Lend.busy
                    icon: LendLook.keyPath
                    text: qsTr("Give it back", "the lent computer")
                    onClicked: Lend.giveBack("back")
                }
            }
        }
    }
}
