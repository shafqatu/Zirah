import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "VpnProviders.js" as V

// A provider's VPN in three steps (the board "Any VPN", step 2): open the page
// in your account there, save a place's file (or the .zip with all of them),
// and copy the two sign-in words when it has them. Ferrix watches Downloads
// while this is open, so the file is picked up by itself.
Item {
    id: pv
    property var host
    property var page
    property var sheets                 // NetVpnSheets: Back goes to its Add a VPN
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property var provider: V.list[0]
    property bool opened: false         // the account's page, in the browser
    property var result: null           // VpnFinder.read's
    property bool adding: false
    readonly property bool many: result !== null && (result.places || []).length > 0
    readonly property bool readOk: result !== null && !result.error && !!result.preview && result.preview.ok === true
    readonly property bool needsWords: provider.signIn !== "" && (result === null || !result.preview || result.preview.signIn === true)
    readonly property bool ready: readOk && !adding && (!needsWords || (userField.text.trim() !== "" && passField.text !== ""))
    width: 0; height: 0
    visible: false

    function close() { if (sheet.open) sheet.close() }
    function open(id) {
        provider = V.byId(id) || V.list[0]
        opened = false
        result = null
        adding = false
        userField.text = ""
        passField.text = ""
        NetExtras.clearError()
        sheet.open = true
    }
    function readFile(path) {
        if (path.startsWith("file:")) path = decodeURIComponent(path.replace(/^file:\/\//, ""))
        result = VpnFinder.read(path)
    }
    function choose() {
        const files = finder.findFiles([".zip", ".ovpn", ".conf"])
        if (!files.length) { host.toast(qsTr("No VPN files in Downloads, Documents or on the Desktop yet.")); return }
        host.picker.open(qsTr("Choose %1’s file").arg(provider.name), files.map((f) => ({ value: f.path, label: f.name, sub: f.folder })), "", (path) => pv.readFile(path))
    }
    function add() {
        if (!ready) return
        adding = true
        const words = needsWords ? { user: userField.text.trim(), password: passField.text } : {}
        if (many) VpnFinder.addPlaces(Object.assign({ name: provider.name, provider: provider.id, place: result.places[0].i }, words), false)
        else { one = words; NetExtras.addVpn(result.text, result.preview.kind === "wireguard" ? "file.conf" : "file.ovpn", provider.name, false) }
    }
    property var one: ({})
    Connections {
        target: NetExtras
        function onVpnAdded(id) {
            if (!pv.adding) return
            const places = pv.many
            pv.adding = false
            passField.text = ""
            sheet.open = false
            if (places) { pv.page.go("vpn-places", id); return }
            if (pv.one.user) NetExtras.setVpn(id, { user: pv.one.user, password: pv.one.password })
            pv.one = {}
            NetExtras.connectVpn(id)
            pv.page.go("vpn")
        }
        function onErrorChanged() { if (NetExtras.error !== "") pv.adding = false }
    }
    Connections {
        target: VpnFinder
        enabled: sheet.open
        function onArrived(path) { pv.readFile(path) }
    }
    QrReader { id: finder }

    component Small: Text { color: pv.c.muted; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5); wrapMode: Text.Wrap }
    component Step: Item {
        id: st
        property int n
        property string title
        property string sub
        property bool done: false
        default property alias more: moreCol.data
        width: parent ? parent.width : 0
        height: stCol.implicitHeight + 26
        Rectangle { width: parent.width; height: 1; color: pv.c.divider }
        Rectangle {
            y: 13; width: 28; height: 28; radius: pv.c.square ? 0 : 14
            color: pv.c.mono ? (st.done ? pv.c.text : pv.c.bg) : st.done ? Paint.alpha(pv.c.ok, 0.16) : "#4F46E5"
            border.width: pv.c.mono ? 1 : 0; border.color: pv.c.text
            PathIcon { visible: st.done; anchors.centerIn: parent; size: 15; lineWidth: 2.8; color: pv.c.mono ? pv.c.bg : pv.c.ok; path: F.icons.check }
            Text { visible: !st.done; anchors.centerIn: parent; text: st.n; color: pv.c.mono ? pv.c.text : "#FFFFFF"; font.family: pv.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
        }
        Column {
            id: stCol
            x: 42; y: 13
            width: parent.width - 42
            spacing: 3
            Text { width: parent.width; wrapMode: Text.Wrap; text: st.title; color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
            Small { width: parent.width; text: st.sub }
            Column { id: moreCol; width: parent.width; topPadding: children.length ? 6 : 0; spacing: 8 }
        }
    }

    NetSheet {
        id: sheet
        host: pv.host
        cardWidth: 680
        Accessible.name: pv.provider.name
        acceptsFiles: true
        onFilesDropped: (urls) => pv.readFile(urls[0].toString())
        onOpenChanged: VpnFinder.watchDownloads(open)

        Row {
            width: parent.width
            spacing: 12
            VpnMark { width: 40; text: pv.provider.mark; hue: pv.provider.hue }
            Column {
                width: parent.width - 52
                anchors.verticalCenter: parent.verticalCenter
                Text { width: parent.width; elide: Text.ElideRight; text: pv.provider.name; color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
                Small { width: parent.width; text: qsTr("Their own app isn’t needed: Ferrix makes the connection itself.") }
            }
        }
        // This computer, through the tunnel, to the provider's places
        Rectangle {
            id: pic
            width: parent.width; height: Math.max(84, 2 * over.implicitHeight + 40)
            radius: pv.c.square ? 0 : 12
            readonly property var d: Paint.deep("#4F46E5", pv.t, pv.c)
            color: pv.c.mono ? pv.c.bg : "#4338CA"
            border.width: pv.c.mono ? 1 : 0; border.color: pv.c.text
            readonly property color ink: pv.c.mono ? pv.c.text : "#FFFFFF"
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("This computer, through an encrypted tunnel, to %1").arg(pv.provider.name)
            PathIcon { x: 26; anchors.verticalCenter: parent.verticalCenter; size: 40; lineWidth: 1.6; color: pic.ink; path: F.icons.laptop }
            Rectangle { id: pipe; x: 92; width: end.x - x - 14; height: 16; radius: pv.c.square ? 0 : 8; anchors.verticalCenter: parent.verticalCenter; color: pv.c.mono ? "transparent" : "#818CF8"; border.width: pv.c.mono ? 1 : 0; border.color: pic.ink
                Row {
                    anchors.centerIn: parent
                    spacing: 12
                    Repeater { model: Math.max(0, Math.floor((parent.parent.width - 20) / 15)); delegate: Rectangle { width: 3; height: 3; radius: 1.5; color: pic.ink } }
                }
            }
            Text { id: over; x: 92; width: end.x - x - 14; anchors.bottom: pipe.top; anchors.bottomMargin: 5; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: qsTr("everything goes through here"); color: pic.ink; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
            Rectangle {
                id: end
                x: parent.width - 118; anchors.verticalCenter: parent.verticalCenter
                width: 54; height: 54; radius: pv.c.square ? 0 : 27
                color: pv.c.mono ? pv.c.bg : "#FFFFFF"; border.width: pv.c.mono ? 1 : 0; border.color: pic.ink
                Text { anchors.centerIn: parent; text: pv.provider.mark; color: pv.c.mono ? pv.c.text : "#4338CA"; font.family: pv.t.font; font.pixelSize: 19; font.weight: Font.Bold }
            }
            Repeater {
                model: [[12, 20, 20], [34, 48, 15], [8, 60, 11]]
                delegate: Rectangle { required property var modelData; x: end.x + 54 + modelData[0]; y: modelData[1] + (pic.height - 84) / 2; width: modelData[2]; height: width; radius: pv.c.square ? 0 : width / 2; color: pic.ink; opacity: 0.65 }
            }
        }

        Column {
            width: parent.width
            spacing: 0
            Step {
                n: 1; done: pv.opened || pv.readOk
                title: qsTr("Open your %1 account").arg(pv.provider.name)
                sub: pv.provider.where !== "" ? qsTr("In your browser, at “%1”.").arg(pv.provider.where)
                                              : qsTr("In your browser. Look for “%1” there, often under “Manual setup” or “Downloads”.").arg(pv.provider.kind === "wireguard" ? "WireGuard" : "OpenVPN")
                PushButton { primary: !pv.opened && !pv.readOk; text: qsTr("Open the page"); onClicked: { pv.opened = true; Qt.openUrlExternally(pv.provider.url) } }
            }
            Step {
                n: 2; done: pv.readOk
                title: qsTr("Save a place’s file there")
                sub: pv.provider.kind === "wireguard" ? qsTr("One .conf file, or a .zip with several.") : qsTr("One .ovpn file, or a .zip with all of them.")
                Rectangle {
                    visible: pv.result !== null
                    width: parent.width; height: gotText.implicitHeight + 16
                    radius: pv.c.itemRadius
                    readonly property color hue: pv.readOk ? pv.c.ok : pv.c.bad
                    color: pv.c.mono ? pv.c.bg : Paint.alpha(hue, 0.1)
                    border.width: 1; border.color: pv.c.mono ? pv.c.text : Paint.alpha(hue, 0.4)
                    PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.6; color: pv.c.mono ? pv.c.text : parent.hue; path: pv.readOk ? F.icons.check : F.icons.warn }
                    Text {
                        id: gotText
                        x: 34; y: 8; width: parent.width - 44
                        wrapMode: Text.Wrap; textFormat: Text.PlainText
                        text: !pv.result ? "" : pv.result.error || (pv.result.preview && pv.result.preview.error)
                              ? (pv.result.fileName || "") + ": " + (pv.result.error || pv.result.preview.error)
                            : pv.many ? (pv.result.countries > 1 ? qsTr("%1: %2 servers in %3 countries").arg(pv.result.fileName).arg(Number(pv.result.count).toLocaleString(Qt.locale(), "f", 0)).arg(pv.result.countries)
                                                                 : qsTr("%1: %2 servers").arg(pv.result.fileName).arg(Number(pv.result.count).toLocaleString(Qt.locale(), "f", 0)))
                            : qsTr("%1: %2").arg(pv.result.fileName).arg(pv.result.preview ? pv.result.preview.server : "")
                        color: pv.c.text; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                Row {
                    spacing: 10
                    PushButton { text: pv.result === null ? qsTr("Choose a file…") : qsTr("Another file…"); onClicked: pv.choose() }
                    Small { visible: pv.result === null; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Or it’s picked up by itself once it’s in Downloads.") }
                }
            }
            Step {
                n: 3
                done: !pv.needsWords ? pv.readOk : userField.text.trim() !== "" && passField.text !== ""
                title: pv.provider.signIn === "" ? qsTr("That’s all") : pv.provider.signIn === "service" ? qsTr("Copy the two sign-in words from the same page") : qsTr("Type your %1 user name and password").arg(pv.provider.name)
                sub: pv.provider.signIn === "" ? qsTr("No sign-in is needed: the file has this computer’s key in it.")
                   : (pv.provider.signIn === "service" ? qsTr("They aren’t your usual e-mail and password.") : qsTr("The ones for their website."))
                     + " " + qsTr("They’re kept on this computer, where only the system can read them.")
                Row {
                    visible: pv.provider.signIn !== ""
                    width: parent.width
                    spacing: 9
                    Field { id: userField; width: (parent.width - 9) / 2; name: placeholder; placeholder: pv.provider.signIn === "service" ? qsTr("Service user name") : qsTr("User name"); input.activeFocusOnTab: true; onAccepted: passField.input.forceActiveFocus() }
                    Field { id: passField; width: (parent.width - 9) / 2; name: placeholder; placeholder: pv.provider.signIn === "service" ? qsTr("Service password") : qsTr("Password"); input.echoMode: TextInput.Password; input.activeFocusOnTab: true; onAccepted: pv.add() }
                }
            }
        }
        Text {
            visible: NetExtras.error !== "" && sheet.open
            width: parent.width; wrapMode: Text.Wrap
            text: NetExtras.error
            color: pv.c.bad; font.family: pv.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            PushButton { text: qsTr("Back"); onClicked: { sheet.close(); pv.sheets.openAdd(false) } }
            PushButton { primary: true; enabled: pv.ready; text: pv.adding ? qsTr("Adding…") : pv.many ? qsTr("Choose a place") : qsTr("Add and connect"); onClicked: pv.add() }
        }
    }
}
