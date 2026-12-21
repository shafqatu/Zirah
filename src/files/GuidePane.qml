import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Files

// The guide beside the files (docs/design.md "The tour and Zirah Help"): what
// can be done with what's chosen, in plain words. A question opens its answer
// and his pen goes around the place: the menu opens as a right click opens it,
// and the person picks. The guide itself changes nothing.
Item {
    id: pane
    required property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool him: Appearance.prefs["professor.show"] !== false
    readonly property var folder: host.folderModel
    readonly property var chosen: host.selection
    readonly property var item: chosen.length === 1 && host.selectedRow >= 0 ? folder.itemAt(host.selectedRow) : null
    property int open: -1

    // ---- what it is ----
    readonly property string kind: {
        if (folder.isTrash) return "trash"
        if (folder.isApps) return chosen.length === 1 ? "app" : "apps"
        if (chosen.length > 1) return "many"
        if (!item) return "none"
        if (item.isDir) return "dir"
        const p = String(chosen[0]).toLowerCase()
        const ends = (re) => re.test(p)
        if (ends(/\.(exe|msi)$/)) return "exe"
        if (item.kind === "pkg" || ends(/\.(deb|rpm|appimage|flatpakref)$/)) return "pkg"
        if (FileOps.isArchive(chosen[0])) return "zip"
        if (ends(/\.(jpe?g|png|webp|gif|heic|avif|tiff?|bmp|svg)$/)) return "pic"
        if (ends(/\.(ods|xlsx?|csv|fods)$/)) return "tab"
        if (ends(/\.pdf$/)) return "pdf"
        if (ends(/\.(odt|docx?|rtf|txt|md|fodt)$/)) return "doc"
        return "file"
    }
    onKindChanged: shut()
    readonly property string path: chosen.length === 1 ? chosen[0] : ""
    onPathChanged: shut()
    function shut() { if (open >= 0) { open = -1; Appearance.point([]); host.popupMenu.close() } }
    Component.onDestruction: Appearance.point([])
    Connections { target: pane.host; function onGuideShownChanged() { pane.shut() } }

    readonly property var headings: ({
        doc: qsTr("With this document you can"), pdf: qsTr("With this PDF you can"), pic: qsTr("With this picture you can"), tab: qsTr("With this table you can"),
        file: qsTr("With this file you can"), dir: qsTr("With this folder you can"), zip: qsTr("With this zip you can"), many: qsTr("With these files you can"),
        exe: qsTr("This is a Windows program"), pkg: qsTr("This installs an app"), trash: qsTr("In the Trash you can"), none: qsTr("In Files you can"),
        apps: qsTr("Among your apps you can"), app: qsTr("With this app you can")
    })
    // { q, d, menu: a line of the right-click menu · room: one of the empty place's menu · find: words on the window, page: a page of Help }
    readonly property var entries: {
        const older = { q: qsTr("Get an older version of it"), d: qsTr("Right-click it and pick Older Versions."), menu: qsTr("Older Versions…") }
        const look = { q: qsTr("Look inside without opening it"), d: qsTr("Press Space. Space again closes it."), menu: qsTr("Quick Look") }
        const send = { q: qsTr("Send it to a phone"), d: qsTr("Right-click it and pick Send to a Nearby Device."), menu: qsTr("Send to a Nearby Device…") }
        const name = { q: qsTr("Give it another name"), d: qsTr("Press F2, or pick Rename."), menu: qsTr("Rename…") }
        const other = { q: qsTr("Open it in another app"), d: qsTr("Right-click it and pick Open With."), menu: qsTr("Open With…") }
        const bin = { q: qsTr("Throw it away"), d: qsTr("Press Delete. It waits in the Trash."), menu: qsTr("Move to Trash") }
        const back = { q: qsTr("Bring back a deleted file"), d: qsTr("Open the Trash, right-click the file and pick Put Back."), find: [qsTr("Trash")] }
        let l = []
        switch (kind) {
        case "doc": l = [older, look, send, name]; break
        case "pdf": l = [{ q: qsTr("Fill it in or sign it"), d: qsTr("Open it with a double-click, then press Fill & Sign."), find: ["#guideFile"] }, look, send, older]; break
        case "pic": l = [send, { q: qsTr("See it big"), d: qsTr("Press Space. The arrows go to the next one."), menu: qsTr("Quick Look") }, other, { q: qsTr("Get back what it was before"), d: older.d, menu: older.menu }]; break
        case "tab": l = [older, look, name]; break
        case "file": l = [other, send, older, name]; break
        case "dir": l = [{ q: qsTr("Make one small file of it"), d: qsTr("Right-click it and pick Compress to Zip."), menu: qsTr("Compress to Zip") },
                         { q: qsTr("Send it to another computer"), d: send.d, menu: send.menu }, name]; break
        case "zip": l = [{ q: qsTr("Take out what’s inside"), d: qsTr("Right-click it and pick Unpack."), menu: qsTr("Unpack") }, send, name]; break
        case "many": l = [{ q: qsTr("Put them in one zip"), d: qsTr("Right-click one of them and pick Compress."), menu: qsTr("Compress %1 Items to Zip").arg(chosen.length) },
                          { q: qsTr("Send them to a phone"), d: qsTr("Right-click one of them and pick Send to a Nearby Device."), menu: send.menu },
                          { q: qsTr("Give them all new names"), d: qsTr("Press F2, or pick Rename."), menu: qsTr("Rename %1 Items…").arg(chosen.length) }]; break
        case "exe": l = [{ q: qsTr("Open it"), d: qsTr("Double-click it. Zirah shows what it is and asks before anything runs."), find: ["#guideFile"] }, bin]; break
        case "pkg": l = [{ q: qsTr("Install it"), d: qsTr("Double-click it. Zirah shows what it brings and asks first."), find: ["#guideFile"] }, bin]; break
        case "trash": l = [{ q: qsTr("Bring a file back"), d: qsTr("Right-click it and pick Put Back."), find: ["#guideFile"] },
                           { q: qsTr("Make room on the disk"), d: qsTr("Press Empty Trash. What’s in it is gone for good."), find: [qsTr("Empty Trash…")] }]; break
        case "apps": case "app": l = [{ q: qsTr("Open one"), d: qsTr("Double-click it."), find: ["#guideFile"] },
                           { q: qsTr("Remove one"), d: kind === "app" ? qsTr("Right-click it and pick Uninstall.") : qsTr("Choose it, then right-click it and pick Uninstall."), menu: kind === "app" ? qsTr("Uninstall…") : "", find: ["#guideFile"] }]; break
        default: l = [{ q: qsTr("Find a file by a part of its name"), d: qsTr("Type in the box at the top."), find: ["#guideSearch"] },
                      { q: qsTr("Make a new folder"), d: qsTr("Right-click an empty place and pick New Folder."), room: qsTr("New Folder") }, back,
                      { q: qsTr("See what’s on a USB stick"), d: qsTr("Plug it in. It shows up on the left."), find: [qsTr("Drives")] }]
        }
        // Only what its own menu has here
        const kept = path !== "" && !(item && item.isDir) && host.hasVersions(path)
        return l.filter(x => x.menu !== older.menu || kept).filter(x => x.menu !== send.menu || folder.path.startsWith("/"))
    }

    function show(i) {
        if (open === i) { shut(); return }
        open = i
        const e = entries[i]
        Appearance.point([])
        if (e.menu) { host.guideMenu(false); Appearance.point([e.menu]) }
        else if (e.room) { host.guideMenu(true); Appearance.point([e.room]) }
        else if (e.find) Appearance.point(e.find)
    }

    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: him.visible ? him.top : more.top }
        anchors.topMargin: 14
        contentWidth: width; contentHeight: list.height + 8
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: list
            x: 12; width: parent.width - 24
            spacing: 2
            Text {
                width: parent.width; wrapMode: Text.Wrap
                leftPadding: 10; rightPadding: 6; bottomPadding: 8
                text: pane.headings[pane.kind]
                color: pane.t.sideText
                font.family: pane.t.font; font.pixelSize: Theme.fs(16.5); font.weight: Font.Bold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Repeater {
                model: pane.entries
                delegate: Rectangle {
                    id: one
                    required property var modelData
                    required property int index
                    readonly property bool on: pane.open === index
                    width: list.width
                    height: words.implicitHeight + 18
                    radius: pane.c.square ? 0 : 8
                    color: press.pressed ? pane.t.press : on || press.containsMouse ? pane.t.sideHover : "transparent"
                    border.width: activeFocus ? 2 : 0
                    border.color: pane.t.style === "mono" ? pane.t.sideText : pane.t.accent
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.q + (on ? ". " + modelData.d : "")
                    Accessible.onPressAction: pane.show(index)
                    Keys.onReturnPressed: pane.show(index)
                    Keys.onSpacePressed: pane.show(index)
                    Column {
                        id: words
                        x: 10; y: 9; width: parent.width - 20
                        spacing: 4
                        Text { width: parent.width; wrapMode: Text.Wrap; text: one.modelData.q; color: pane.t.sideText; font.family: pane.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold }
                        Text { visible: one.on; width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.12; text: one.modelData.d; color: pane.t.sideMuted; font.family: pane.t.font; font.pixelSize: Theme.fs(14) }
                    }
                    MouseArea { id: press; anchors.fill: parent; hoverEnabled: true; onClicked: pane.show(one.index) }
                }
            }
        }
    }
    Professor {
        id: him
        visible: pane.him && pane.height > 430
        active: visible && pane.host.guideShown
        anchors.right: parent.right; anchors.rightMargin: 14
        anchors.bottom: more.top
        width: Math.min(172, parent.width - 70); height: width
        move: pane.open >= 0 ? "draws" : "reads"
        onMoveChanged: play()
        description: qsTr("The professor, with a book")
    }
    // The rest is in Help, at Files' pages
    Item {
        id: more
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 46
        Rectangle { width: parent.width; height: 1; color: pane.t.sideBorder }
        Text {
            id: link
            anchors.centerIn: parent
            text: qsTr("More in Zirah Help")
            color: pane.t.sideText
            font.family: pane.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; font.underline: true
            activeFocusOnTab: true
            function go() { Appearance.openHelp("app:org.zirah.Files") }
            Accessible.role: Accessible.Link
            Accessible.name: text
            Accessible.onPressAction: go()
            Keys.onReturnPressed: go()
            Keys.onSpacePressed: go()
            Rectangle { visible: link.activeFocus; anchors.fill: parent; anchors.margins: -4; color: "transparent"; border.width: 2; border.color: pane.t.accent }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: link.go() }
        }
    }
}
