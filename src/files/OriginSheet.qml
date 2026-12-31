import QtQuick
import Zirah.Ui
import Zirah.Files

// Where a file came from (the menu's "Where it came from", src/once): the way
// it took, from a site, a person or a device, through the app that saved it,
// to here; then the whole address, the page it was on, and when. Forgetting
// takes the marks off the file: Zirah then treats it like one you made.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 110
    required property var host
    property string path: ""
    property var origin: ({ known: false })      // FileOps.cameFrom's
    property var item: null                      // the file's row, for its picture
    property string problem: ""
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property string name: item && item.name ? item.name : path.split("/").pop()
    readonly property string globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z"

    function ask(p, row) {
        const o = FileOps.cameFrom(p)
        if (!o.known) return
        path = p
        item = row || null
        origin = o
        problem = ""
        visible = true
        box.forceActiveFocus()
    }
    function close() { visible = false; sheet.host.focusView() }
    function forget() {
        const why = FileOps.forgetOrigin(path)
        if (why) { problem = why; return }
        sheet.host.folderModel.refresh()
        close()
        sheet.host.toast(qsTr("Forgotten. Zirah treats it like a file you made."))
    }
    // Who sent it, without the address: "Anna Smith <anna@example.com>" is Anna Smith
    function person(from) {
        const at = from.indexOf("<")
        return at > 0 ? from.slice(0, at).trim().replace(/^"|"$/g, "") : from
    }
    function tint(a) { const q = Qt.color(t.accent); return Qt.rgba(q.r, q.g, q.b, a) }

    // The app that saved it, as the dock draws it
    readonly property var saver: {
        const by = origin.by || ""
        if (by === "Downloads") return { id: "org.zirah.Downloads", icon: "", name: qsTr("Downloads") }
        if (by === "Mail") return { id: "org.zirah.Mail", icon: "", name: qsTr("Mail") }
        if (by === "Nearby Share") return { id: "org.zirah.Nearby", icon: "", name: qsTr("Nearby Share") }
        if (by === "Zirah Remote") return { id: "", icon: "", name: qsTr("Remote desktop"), screen: true }
        const icons = { "Firefox": "firefox-esr", "Chromium": "chromium", "Google Chrome": "google-chrome", "Microsoft Edge": "microsoft-edge", "Brave": "brave-browser" }
        return { id: by, icon: icons[by] || "", name: by }
    }
    readonly property string folderName: {
        const dir = path.slice(0, path.lastIndexOf("/"))
        return dir === FileOps.homePath ? qsTr("Home") : dir.slice(dir.lastIndexOf("/") + 1)
    }

    component Heading: Text {
        color: sheet.t.muted
        font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.letterSpacing: 0.4
    }
    component Stop: Column {
        id: stop
        property string label: ""
        default property alias picture: holder.data
        spacing: 7
        Item { id: holder; anchors.horizontalCenter: parent.horizontalCenter; width: 52; height: 52 }
        Text {
            width: stop.width
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
            text: stop.label
            textFormat: Text.PlainText
            color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        }
    }
    // Dots on the way from one to the next
    component Way: Item {
        height: 52
        Row {
            anchors.centerIn: parent
            spacing: 6
            Repeater {
                model: Math.max(3, Math.floor((parent.parent.width - 8) / 10))
                delegate: Rectangle {
                    required property int index
                    width: 4; height: 4; radius: sheet.square ? 0 : 2
                    color: sheet.mono ? sheet.t.text : sheet.tint(0.75)
                }
            }
        }
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.28) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: sheet.close() }

    Glass {
        id: box
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(500, sheet.width - 40)
        height: col.implicitHeight + 40
        focus: true
        Keys.onEscapePressed: sheet.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        MouseArea { anchors.fill: parent }

        Column {
            id: col
            x: 20; y: 20
            width: parent.width - 40
            spacing: 14

            Text {
                id: title
                width: parent.width
                elide: Text.ElideMiddle
                text: qsTr("Where “%1” came from").arg(sheet.name)
                textFormat: Text.PlainText
                color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            }

            // The way it took
            Rectangle {
                width: parent.width; height: way.height + 28
                radius: sheet.square ? 0 : 12
                color: sheet.mono ? "transparent" : sheet.tint(sheet.t.dark ? 0.1 : 0.06)
                border.width: 1; border.color: sheet.mono ? sheet.t.text : sheet.tint(0.22)
                Row {
                    id: way
                    y: 14
                    anchors.horizontalCenter: parent.horizontalCenter
                    readonly property real stopW: Math.floor((parent.width - 20) * 0.27)
                    readonly property real wayW: Math.floor((parent.width - 20 - 3 * stopW) / 2)
                    Stop {
                        width: way.stopW
                        label: sheet.origin.kind === "mail" ? sheet.person(sheet.origin.from || "")
                             : sheet.origin.kind === "nearby" ? (sheet.origin.from || "")
                             : sheet.origin.kind === "remote" ? (sheet.origin.from || qsTr("Another computer"))
                             : (sheet.origin.site || qsTr("The internet"))
                        Avatar {
                            visible: sheet.origin.kind === "mail"
                            size: 50; anchors.centerIn: parent
                            name: sheet.person(sheet.origin.from || "")
                        }
                        Rectangle {
                            visible: sheet.origin.kind !== "mail"
                            anchors.centerIn: parent
                            width: 50; height: 50; radius: sheet.square ? 0 : 25
                            color: sheet.mono ? "transparent" : sheet.tint(sheet.t.dark ? 0.26 : 0.14)
                            border.width: sheet.mono ? 1.5 : 0; border.color: sheet.t.text
                            PathIcon {
                                anchors.centerIn: parent
                                size: 26; lineWidth: 1.8
                                path: sheet.origin.kind === "nearby" ? "M8 3h8a1.5 1.5 0 0 1 1.5 1.5v15A1.5 1.5 0 0 1 16 21H8a1.5 1.5 0 0 1-1.5-1.5v-15A1.5 1.5 0 0 1 8 3z M11 18h2"
                                    : sheet.origin.kind === "remote" ? "M4 5h16v11H4z M9 20h6 M12 16v4" : sheet.globe
                                color: sheet.mono ? sheet.t.text : sheet.t.accent
                            }
                        }
                    }
                    Way { width: way.wayW }
                    Stop {
                        width: way.stopW
                        label: sheet.saver.name || qsTr("An app")
                        AppIcon { id: saverIcon; visible: sheet.saver.icon !== "" || illustrated; size: 48; anchors.centerIn: parent; appId: sheet.saver.id; icon: sheet.saver.icon }
                        IconTile { visible: !saverIcon.visible; size: 46; anchors.centerIn: parent; path: sheet.saver.screen ? "M4 5h16v11H4z M9 20h6 M12 16v4" : "M12 4v11 M7 10l5 5l5-5 M5 20h14"; fg: "#2563EB"; bg: "#DBEAFE" }
                    }
                    Way { width: way.wayW }
                    Stop {
                        width: way.stopW
                        label: sheet.folderName
                        ItemIcon {
                            anchors.centerIn: parent
                            width: 56; height: 50
                            kind: sheet.item ? sheet.item.kind : "doc"
                            path: sheet.path
                            thumb: sheet.item ? sheet.item.thumb === true : false
                            modified: sheet.item ? sheet.item.modified : 0
                            iconSource: sheet.item ? sheet.item.icon : ""
                            badge: sheet.item ? sheet.item.badge === true : false
                            web: true
                        }
                    }
                }
            }

            // Who sent it
            Column {
                visible: sheet.origin.kind === "mail"
                width: parent.width; spacing: 5
                Heading { text: qsTr("WHO SENT IT") }
                Text {
                    width: parent.width; wrapMode: Text.WrapAtWordBoundaryOrAnywhere; maximumLineCount: 3; elide: Text.ElideRight
                    text: sheet.origin.from || ""
                    textFormat: Text.PlainText
                    color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13)
                }
                Row {
                    visible: sheet.origin.newSender === true
                    spacing: 7
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; path: "M12 4L2.8 20h18.4z M12 10v4.5 M12 17.2h.01"; color: sheet.mono ? sheet.t.text : sheet.t.warnDot }
                    Text { text: qsTr("You hadn’t written to them before."); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                }
            }

            // The whole address, and the page
            Column {
                visible: !!sheet.origin.url
                width: parent.width; spacing: 6
                Heading { text: qsTr("THE ADDRESS") }
                Text {
                    width: parent.width; wrapMode: Text.WrapAnywhere; maximumLineCount: 6; elide: Text.ElideRight
                    text: sheet.origin.url || ""
                    textFormat: Text.PlainText
                    color: sheet.t.text; font.family: "monospace"; font.pixelSize: Theme.fs(12)
                }
                PushButton {
                    fontSize: 12.5
                    text: qsTr("Copy Address")
                    onClicked: { FileOps.copyPaths([sheet.origin.url]); sheet.host.toast(qsTr("The address is copied.")) }
                }
            }
            Column {
                visible: !!sheet.origin.page && sheet.origin.page !== sheet.origin.url
                width: parent.width; spacing: 6
                Heading { text: qsTr("THE PAGE IT WAS ON") }
                Text {
                    width: parent.width; wrapMode: Text.WrapAnywhere; maximumLineCount: 4; elide: Text.ElideRight
                    text: sheet.origin.page || ""
                    textFormat: Text.PlainText
                    color: sheet.t.text; font.family: "monospace"; font.pixelSize: Theme.fs(12)
                }
            }
            Column {
                visible: savedText.text !== ""
                width: parent.width; spacing: 5
                Heading { text: sheet.origin.kind === "nearby" ? qsTr("RECEIVED") : qsTr("SAVED") }
                Text {
                    id: savedText
                    width: parent.width; wrapMode: Text.Wrap
                    text: {
                        const parts = []
                        if (sheet.origin.when) parts.push(sheet.origin.when)
                        if (sheet.origin.by) parts.push(qsTr("by %1").arg(sheet.saver.name))
                        if (sheet.origin.check) parts.push(sheet.origin.check)
                        return parts.join(" · ")
                    }
                    textFormat: Text.PlainText
                    color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13)
                }
            }

            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Zirah can ask before it opens programs, macros and attachments that came from the internet. This note is kept on the file itself, and goes along when it’s copied or unpacked.")
                color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Text {
                visible: sheet.problem !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: sheet.problem
                color: sheet.mono ? sheet.t.text : sheet.t.danger; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            }
            Item {
                width: parent.width; height: doneBtn.height
                PushButton { fontSize: 12.5; text: qsTr("Forget Where It Came From"); onClicked: sheet.forget() }
                PushButton { id: doneBtn; anchors.right: parent.right; primary: true; fontSize: 12.5; text: qsTr("Done"); onClicked: sheet.close() }
            }
        }
    }
}
