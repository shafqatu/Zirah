import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Web Apps (the canvas board "Web Apps"): four tabs, a tile
// and a switch each. A site turned on is an app of its own: its real icon
// (fetched from the site, shown as it is in every theme), its own window and
// its own sign-in. Watch: the streaming services (all but YouTube need
// Google's video add-on, fetched once, the first time); Work; Talk; Your own:
// sites made with Make App in Firefox. Nothing else to set.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property string tab: "watch"
    readonly property var video: WebApps.video || ({})
    readonly property bool videoHere: page.video.available !== false
    readonly property var tabs: [
        { value: "watch", label: qsTr("Watch") }, { value: "work", label: qsTr("Work") },
        { value: "talk", label: qsTr("Talk") }, { value: "own", label: qsTr("Your own") }]
    readonly property var shown: (WebApps.apps || []).filter((a) => a.category === page.tab)

    Component.onCompleted: if (page.video.known !== true) WebApps.checkVideo()

    function count(cat) { return (WebApps.apps || []).filter((a) => a.category === cat).length }
    function waits(a) { return a.protectedVideo && !page.videoHere }
    // A letter tile's colour, from the app's id (Zirah's hues, not the site's)
    function hueOf(id) {
        const hues = ["#0F766E", "#B45309", "#6D28D9", "#BE185D", "#475569", "#047857", "#4F46E5", "#0369A1", "#C2410C", "#1D4ED8"]
        let h = 0
        for (let i = 0; i < id.length; ++i) h = (h * 31 + id.charCodeAt(i)) % 9973
        return hues[h % hues.length]
    }
    function toggle(a, on) {
        if (on) { WebApps.turnOn(a.id); return }
        if (a.own) {
            host.confirm.ask(qsTr("Remove %1?").arg(a.name), qsTr("It leaves your apps, and its sign-in goes with it. You can make it again from Firefox."),
                             qsTr("Remove"), () => WebApps.turnOff(a.id, true))
            return
        }
        host.confirm.ask(qsTr("Remove %1?").arg(a.name),
                         qsTr("It leaves your dock. You can add it again here any time, and it will still be signed in unless you sign out too."),
                         qsTr("Remove"), () => WebApps.turnOff(a.id, false),
                         { danger: false, alt: qsTr("Remove and sign out"), onAlt: () => WebApps.turnOff(a.id, true) })
    }

    // ---- Watch, Work, Talk, Your own
    Segmented {
        itemHeight: 30
        fontSize: 13
        options: page.tabs.map((x) => ({ value: x.value, label: x.label + "  " + page.count(x.value) }))
        current: page.tab
        onPicked: (v) => page.tab = v
    }

    // ---- the tab's apps
    Flow {
        id: grid
        width: parent.width
        spacing: 14
        readonly property real tileW: Math.floor((width - 2 * spacing) / 3)

        Repeater {
            model: page.shown
            delegate: Rectangle {
                id: tile
                required property var modelData
                readonly property var a: modelData
                readonly property bool busy: WebApps.busyId === a.id
                readonly property bool off: page.waits(a)
                width: grid.tileW
                height: 214
                radius: page.c.radius + 2
                color: page.c.card
                border.width: a.on && page.c.mono ? 2 : 1
                border.color: a.on && !page.c.mono && !page.c.square ? Paint.alpha(page.c.accent, 0.35) : page.c.cardBorder
                // An app that's on: a light wash of the accent over the card (the card
                // may be see-through, as in Glass and the dark looks)
                Rectangle {
                    anchors.fill: parent; radius: parent.radius
                    visible: tile.a.on && !page.c.mono
                    color: Paint.alpha(page.c.accent, Paint.isDark(page.c) ? 0.12 : 0.05)
                }

                Column {
                    x: 14; y: 16
                    width: parent.width - 28
                    spacing: 8

                    // The site's own icon, unchanged; a Zirah letter tile when it has none
                    Item {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 72; height: 72
                        opacity: tile.off ? 0.4 : 1
                        Image {
                            anchors.fill: parent
                            visible: tile.a.icon !== ""
                            source: tile.a.icon !== "" ? "file://" + tile.a.icon : ""
                            sourceSize: Qt.size(144, 144)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }
                        Rectangle {
                            anchors.fill: parent
                            visible: tile.a.icon === ""
                            radius: page.c.square ? 0 : 17
                            color: page.c.mono ? "#FFFFFF" : page.hueOf(tile.a.id)
                            border.width: page.c.mono ? 2 : 0
                            border.color: "#000000"
                            Text {
                                anchors.centerIn: parent
                                text: tile.a.letter
                                color: page.c.mono ? "#000000" : "#FFFFFF"
                                font.family: page.t.font; font.pixelSize: 34; font.weight: Font.Bold
                            }
                        }
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: tile.a.name
                        elide: Text.ElideRight
                        color: page.c.text; opacity: tile.off ? 0.5 : 1
                        font.family: page.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: tile.off ? qsTr("Not on this computer yet") : (WebApps.errorId === tile.a.id ? WebApps.error : tile.a.caption)
                        wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                        color: WebApps.errorId === tile.a.id ? page.c.bad : page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }

                // While it is being added: what it's doing, and the download
                Column {
                    visible: tile.busy
                    x: 14; width: parent.width - 28
                    anchors.bottom: bottomRow.top; anchors.bottomMargin: 8
                    spacing: 5
                    Rectangle {
                        width: parent.width; height: 6
                        radius: page.c.square ? 0 : 3
                        color: page.c.tOff
                        visible: WebApps.progress >= 0
                        Rectangle { width: parent.width * Math.max(0, WebApps.progress); height: parent.height; radius: parent.radius; color: page.c.accent }
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: WebApps.progressText
                        color: page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(11)
                    }
                }

                Item {
                    id: bottomRow
                    x: 14; width: parent.width - 28; height: 40
                    anchors.bottom: parent.bottom
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 1
                        text: tile.busy ? (tile.a.on ? qsTr("Removing…") : qsTr("Adding…"))
                            : tile.a.on ? (tile.a.own ? qsTr("In your apps") : qsTr("In your dock")) : qsTr("Off")
                        color: tile.a.on ? page.c.ok : page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    PushButton {
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 1
                        anchors.right: sw.left; anchors.rightMargin: 10
                        visible: tile.a.on && !tile.busy
                        text: qsTr("Open")
                        fontSize: 12
                        onClicked: WebApps.open(tile.a.id)
                    }
                    Toggle {
                        id: sw
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 1
                        name: tile.a.name
                        checked: tile.a.on
                        enabled: !tile.off && WebApps.busyId === ""
                        onToggled: (on) => page.toggle(tile.a, on)
                    }
                }
            }
        }

        // Your own: how to make one
        Rectangle {
            visible: page.tab === "own"
            width: grid.tileW; height: 214
            radius: page.c.radius + 2
            color: "transparent"
            border.width: 1; border.color: page.c.cardBorder
            Column {
                x: 16; y: 18; width: parent.width - 32
                spacing: 10
                Rectangle {
                    width: parent.width; height: 70
                    radius: page.c.square ? 0 : 8
                    color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                    Rectangle {
                        x: 8; y: 8; width: parent.width - 16; height: 22
                        radius: page.c.square ? 0 : 5
                        color: page.c.fieldBg; border.width: 1; border.color: page.c.fieldBorder
                        Text { x: 8; anchors.verticalCenter: parent.verticalCenter; text: "music.example.com"; color: page.c.muted; font.family: page.t.font; font.pixelSize: 10 }
                        Rectangle {
                            anchors.right: parent.right; anchors.rightMargin: 3; anchors.verticalCenter: parent.verticalCenter
                            width: makeLabel.implicitWidth + 14; height: 16
                            radius: page.c.square ? 0 : 4
                            color: page.c.mono ? "#000000" : page.c.accent
                            Text { id: makeLabel; anchors.centerIn: parent; text: qsTr("+ Make App"); color: "#FFFFFF"; font.family: page.t.font; font.pixelSize: 10; font.weight: Font.Bold }
                        }
                    }
                }
                Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("Make your own"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                Text {
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: qsTr("Open the site in Firefox, click “Make this site an app” at the end of the address bar, then Make App.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
    }

    // ---- one plain line
    Rectangle {
        width: parent.width
        height: footer.implicitHeight + 22
        radius: page.c.radius
        readonly property bool warn: page.tab === "watch" && !page.videoHere
        color: warn && !page.c.mono ? Paint.alpha(page.c.warn, 0.12) : page.c.card
        border.width: 1
        border.color: warn && !page.c.mono ? Paint.alpha(page.c.warn, 0.45) : page.c.cardBorder
        PathIcon {
            x: 14; anchors.verticalCenter: parent.verticalCenter
            size: 16
            color: parent.warn ? page.c.warn : page.c.muted
            path: parent.warn ? "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2" : "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5h.01"
        }
        Text {
            id: footer
            x: 40; width: parent.width - 54
            anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.Wrap
            color: page.c.text
            font.family: page.t.font; font.pixelSize: Theme.fs(12)
            text: {
                if (page.tab === "watch")
                    return page.videoHere
                        ? qsTr("The first one you turn on, other than YouTube, downloads Google’s video add-on that these services need (22 MB). Each app has its own sign-in.")
                        : qsTr("Five of these need a video add-on from Google that isn’t made for this computer yet. They can be turned on as soon as it is.")
                if (page.tab === "work") return qsTr("Each app has its own sign-in, your company’s sign-in page included. Calls use the camera and microphone only while you’re in one.")
                if (page.tab === "talk") return qsTr("Each app has its own sign-in. Links people send you open in your browser.")
                return qsTr("Apps you make get their own sign-in and window, and no way into your files.")
            }
        }
    }
    Text {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("Names and icons belong to their owners. Zirah isn’t connected with these companies.")
        color: page.c.muted
        font.family: page.t.font; font.pixelSize: Theme.fs(11)
    }
}
