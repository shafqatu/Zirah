import QtQuick
import Zirah.Ui
import Zirah.Clouds
import Zirah.Files
import "CloudParts.js" as P

// Share a link (the board's sheet): the service makes the link; Zirah shows
// only the choices that service has (Nextcloud: view or edit, an end date, a
// password; Google Drive, OneDrive, Dropbox: anyone with the link can view)
// and says plainly what the link lets people do. Stop sharing ends it at the
// service. The link goes on the clipboard, or to Mail or Nearby Share.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 110
    required property var host
    property string path: ""
    property var drive: ({})
    property string url: ""
    property string linkId: ""
    property string can: "view"
    property int days: 7
    property string password: ""
    property bool busy: false
    property string problem: ""
    property var others: []
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool nextcloud: drive.kind === "nextcloud"
    readonly property string name: path.split("/").pop()

    function ask(p) {
        path = p
        drive = Clouds.driveFor(p)
        url = ""; linkId = ""; problem = ""; can = "view"; days = 7; busy = false
        password = nextcloud ? makePassword() : ""
        others = []
        visible = true
        box.forceActiveFocus()
        if (nextcloud) listOthers()
    }
    function close() { visible = false; sheet.host.focusView() }
    // Words people can read aloud: "mint-falcon-42"
    function makePassword() {
        const a = ["mint", "amber", "river", "cedar", "lunar", "maple", "coral", "frost", "olive", "slate", "ember", "willow"]
        const b = ["falcon", "harbor", "meadow", "canyon", "lantern", "comet", "orchid", "summit", "pebble", "breeze", "anchor", "violet"]
        const r = (n) => Math.floor(Math.random() * n)
        return a[r(a.length)] + "-" + b[r(b.length)] + "-" + (10 + r(90))
    }
    function listOthers() {
        Clouds.ask("shares", { path: drive.mount }, (r) => { if (!r.error) sheet.others = r.shares || [] })
    }
    function make() {
        busy = true
        problem = ""
        const args = { path: path, can: can }
        if (nextcloud) {
            if (days > 0) { const d = new Date(Date.now() + days * 86400000); args.expires = d.toISOString().slice(0, 10) }
            if (password) args.password = password
        } else if (days > 0) args.expiresIn = days + "d"
        Clouds.ask("share", args, (r) => {
            busy = false
            if (r.error) { problem = r.error; return }
            url = r.url
            linkId = r.id || ""
            FileOps.copyPaths([url])
            if (nextcloud) listOthers()
        })
    }
    function stop(id, p) {
        Clouds.ask("unshare", { path: p, id: id }, (r) => {
            if (r.error) { problem = r.error; return }
            if (id === linkId) { url = ""; linkId = "" }
            sheet.host.toast(qsTr("That link doesn’t work any more."))
            if (nextcloud) listOthers()
        })
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.28) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: sheet.close() }

    Glass {
        id: box
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(560, sheet.width - 40)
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

            Row {
                spacing: 12
                ItemIcon { width: 46; height: 40; kind: "doc"; path: sheet.path }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: col.width - 58
                    spacing: 2
                    Text { id: title; width: parent.width; elide: Text.ElideMiddle; text: qsTr("Share “%1”").arg(sheet.name); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("%1 makes the link; Zirah copies it for you.").arg(P.whoLine(sheet.drive))
                        color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // Who can open it: what this service offers
            Text { text: qsTr("WHO CAN OPEN IT"); color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.letterSpacing: 0.4 }
            Rectangle {
                width: parent.width; height: whoCol.implicitHeight + 20
                radius: sheet.c.radius
                color: sheet.mono ? sheet.c.bg : Qt.rgba(Qt.color(sheet.c.accent).r, Qt.color(sheet.c.accent).g, Qt.color(sheet.c.accent).b, 0.08)
                border.width: sheet.mono ? 2 : 1.5; border.color: sheet.mono ? sheet.c.text : sheet.c.accent
                Column {
                    id: whoCol
                    x: 12; y: 10; width: parent.width - 24; spacing: 2
                    Text { text: qsTr("Anyone with the link"); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: sheet.nextcloud ? qsTr("No sign-in needed. With a password, only people you tell it to can open it.")
                                              : qsTr("No sign-in needed. %1 offers only this kind of link to other apps; people-only links are made on its web page.").arg(sheet.drive.label || "")
                        color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }

            Grid {
                columns: 2
                columnSpacing: 14; rowSpacing: 10
                verticalItemAlignment: Grid.AlignVCenter
                Text { visible: sheet.nextcloud; text: qsTr("They can"); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
                Segmented {
                    visible: sheet.nextcloud
                    options: [{ label: qsTr("View", "permission: can view"), value: "view" }, { label: qsTr("Edit"), value: "edit" }]
                    current: sheet.can
                    onPicked: (v) => sheet.can = v
                }
                Text { text: qsTr("Ends"); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
                Segmented {
                    options: [{ label: qsTr("Never"), value: 0 }, { label: qsTr("1 day"), value: 1 }, { label: qsTr("7 days"), value: 7 }, { label: qsTr("30 days"), value: 30 }]
                    current: sheet.days
                    onPicked: (v) => sheet.days = v
                }
                Text { visible: sheet.nextcloud; text: qsTr("Password"); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
                Field {
                    visible: sheet.nextcloud
                    width: 220
                    text: sheet.password
                    placeholder: qsTr("No password")
                    onEdited: sheet.password = text
                }
            }

            // The link, once made
            Rectangle {
                visible: sheet.url !== ""
                width: parent.width; height: linkCol.implicitHeight + 20
                radius: sheet.c.radius
                color: sheet.mono ? sheet.c.bg : sheet.c.card
                border.width: 1; border.color: sheet.mono ? sheet.c.text : sheet.c.cardBorder
                Column {
                    id: linkCol
                    x: 12; y: 10; width: parent.width - 24; spacing: 8
                    Text { text: qsTr("THE LINK"); color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.letterSpacing: 0.4 }
                    Text { width: parent.width; wrapMode: Text.WrapAnywhere; text: sheet.url; color: sheet.t.text; font.family: "monospace"; font.pixelSize: Theme.fs(12) }
                    Row {
                        spacing: 8
                        PushButton { primary: true; fontSize: 12.5; text: qsTr("Copy link"); onClicked: { FileOps.copyPaths([sheet.url]); sheet.host.toast(qsTr("The link is copied.")) } }
                        PushButton { fontSize: 12.5; text: qsTr("Send with Nearby Share"); onClicked: sheet.host.sendLinkNearby(sheet.url) }
                    }
                    Text {
                        visible: sheet.password !== "" && sheet.nextcloud
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Password: %1. Send it separately from the link.").arg(sheet.password)
                        color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }

            // This drive's other links (Nextcloud lists them)
            Column {
                visible: sheet.others.length > 0
                width: parent.width; spacing: 6
                Text { text: qsTr("YOUR OTHER LINKS HERE"); color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.letterSpacing: 0.4 }
                Repeater {
                    model: sheet.others.slice(0, 4)
                    delegate: Item {
                        required property var modelData
                        width: parent.width; height: 32
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - stopText.implicitWidth - 12
                            Text { width: parent.width; elide: Text.ElideMiddle; text: modelData.path.split("/").pop(); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Text {
                                text: (modelData.edit ? qsTr("can edit") : qsTr("can view")) + " · " + (modelData.expires ? qsTr("ends %1").arg(String(modelData.expires).slice(0, 10)) : qsTr("no end date"))
                                      + (modelData.password ? " · " + qsTr("password") : "")
                                color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                        Text {
                            id: stopText
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Stop sharing")
                            color: sheet.t.danger; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                            MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: sheet.stop(modelData.id, sheet.drive.mount + modelData.path) }
                        }
                    }
                }
            }

            Text {
                visible: sheet.problem !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: sheet.problem
                color: sheet.t.danger; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Links differ by service: Nextcloud can let people edit, end on a date and ask a password; Google Drive, OneDrive and Dropbox give view-only links to other apps; WebDAV and iCloud Drive make none.")
                color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
            }
            Item {
                width: parent.width; height: doneBtn.height
                PushButton {
                    visible: sheet.url !== ""
                    danger: true; fontSize: 12.5
                    text: qsTr("Stop sharing")
                    onClicked: sheet.stop(sheet.linkId, sheet.path)
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { fontSize: 12.5; text: sheet.url ? qsTr("Done") : qsTr("Cancel"); onClicked: sheet.close(); id: doneBtn }
                    PushButton {
                        visible: sheet.url === ""
                        primary: true; fontSize: 12.5
                        enabled: !sheet.busy
                        text: sheet.busy ? qsTr("Making it…") : qsTr("Make the link")
                        onClicked: sheet.make()
                    }
                }
            }
        }
    }
}
