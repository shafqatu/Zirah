import QtQuick
import Zirah.Ui
import Zirah.Files

// While this computer is lent (src/lend), under the borrower's own files: what
// becomes of them ("Kept until Sam takes the computer back…", not for a
// Partner's kept desktop) and Copy to a stick, for what's selected, with Files'
// own copying. Never in the owner's Files, never in a folder the owner shared.
Item {
    id: bar
    required property var host
    readonly property var folder: host.folderModel
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: host.mono
    readonly property string home: FileOps.homePath
    readonly property string share: (Lend.status.share || "") !== "" ? home + "/" + Lend.status.share : ""
    readonly property string here: folder.path || ""
    readonly property bool mine: here === home || (here.startsWith(home + "/") && (share === "" || (here !== share && !here.startsWith(share + "/"))))
    readonly property bool kept: (Lend.status.space || "") === "kept"
    // Sticks plugged in now, that take things
    readonly property var sticks: FileOps.drives.filter(d => d.state === "open" && !d.readOnly && (d.path || "") !== "")
    readonly property var picked: host.selection
    readonly property string why: sticks.length === 0 ? qsTr("Plug in a stick to copy to it")
                                : picked.length === 0 ? qsTr("Select what to copy first") : ""
    property var asked: []                   // the sticks the menu offered
    readonly property color brassInk: mono ? t.cText : t.dark ? "#E3B04B" : "#8A5A12"

    visible: Lend.borrower && mine
    height: visible ? Math.max(44, Math.max(note.implicitHeight, copy.height) + 16) : 0

    function start() {
        if (why !== "") { host.toast(why); return }
        if (sticks.length === 1) { copyTo(sticks[0].path); return }
        asked = sticks
        const p = copy.mapToItem(host.popupMenu, 0, copy.height + 4)
        host.popupMenu.openAt(p.x, p.y, sticks.map((d, i) => ({ id: "stick:" + i, label: d.name, detail: d.freeText ? qsTr("%1 free").arg(d.freeText) : "" })))
    }
    // From the menu (Main.qml's run(): "stick:N")
    function chosen(i) { const d = asked[i]; if (d) copyTo(d.path) }
    function copyTo(path) {
        const msg = FileOps.copyTo(picked, path)
        if (msg) host.toast(msg)
    }

    Rectangle { width: parent.width; height: 1; color: bar.host.divider }
    Row {
        x: 16; anchors.verticalCenter: parent.verticalCenter
        width: parent.width - 32 - copyRow.width - 12
        spacing: 8
        visible: !bar.kept
        PathIcon {
            anchors.verticalCenter: parent.verticalCenter
            size: 15; lineWidth: 2; color: bar.brassInk
            path: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01"
        }
        Text {
            id: note
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 23
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: qsTr("Kept until %1 takes the computer back. %1 decides: a folder for you, or thrown away.").arg(Lend.ownerFirst)
            color: bar.c.muted
            font.family: bar.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Row {
        id: copyRow
        anchors.right: parent.right; anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: bar.why !== ""
            text: bar.why
            color: bar.c.muted
            font.family: bar.t.font; font.pixelSize: Theme.fs(11.5)
        }
        PushButton {
            id: copy
            anchors.verticalCenter: parent.verticalCenter
            fontSize: 12
            icon: "M9 2.5h6v5H9z M7 7.5h10v11a3 3 0 0 1-3 3h-4a3 3 0 0 1-3-3z M10.5 5h.01 M13.5 5h.01"
            text: qsTr("Copy to a stick")
            enabled: bar.why === "" && !FileOps.busy
            onClicked: bar.start()
            Accessible.description: bar.why
        }
    }
}
