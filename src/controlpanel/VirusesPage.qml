import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "NetFormat.js" as F

// Security Center › Viruses (the canvas board VirusAround; src/viruscheck):
// the five gates a virus would have to pass, of which the list is one; the
// list and its age, when a check is made or offered, the last checks, and the
// way to what's locked away (security/viruses/away, VirusesAway.qml). Reached
// by its card in Security Center and by searching "antivirus".
Column {
    id: view
    property var page                        // SecurityPage, for the way back
    property var host
    property string part: ""                 // "away": what's locked away
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool wide: width / Theme.textScale > 640
    function showPart(p) { part = p === "away" ? "away" : "" }
    Component.onCompleted: Viruses.refresh()
    Connections { target: Viruses; function onSaid(text) { if (view.host) view.host.toast(text) } }

    Loader {
        active: view.part === "away"; visible: active
        width: parent.width
        sourceComponent: VirusesAway { pageView: view }
    }

    Column {
        visible: view.part === ""
        width: parent.width
        spacing: 14
        NetHead {
            page: view.page
            crumbs: [{ label: qsTr("Security Center"), view: "" }]
            title: qsTr("Viruses")
            sub: qsTr("Most are stopped without any list. The check is one gate of five.")
            PushButton { height: 30; visible: Viruses.here; text: qsTr("Check for viruses…"); onClicked: Viruses.check() }
        }

        // ---- the five gates ----
        HeroCard {
            id: hero
            width: parent.width
            height: art.height + names.height + 42
            VirusArt {
                id: art
                x: 8; y: 14
                width: parent.width - 16; height: Math.min(190, width * 164 / 800)
                vw: 800; vh: 164
                readonly property var a: VirusLook.art
                VirusPath { d: "M0 152h800"; stroke: art.a.line; line: 3 }
                VirusPath { d: "M8 132H792"; stroke: art.a.v; line: 3; dash: [0.7, 3] }
                Repeater {
                    model: [96, 248, 400, 552, 704]
                    delegate: Item {
                        id: gate
                        required property int modelData
                        required property int index
                        x: modelData
                        VirusPath { d: "M-25 150V66a25 25 0 0 1 50 0v84"; fill: art.a.paper; stroke: gate.index === 1 ? art.a.v : art.a.wall; line: 10; flat: true; dash: gate.index === 1 ? [1.1, 0.7] : [] }
                        VirusPath { d: "M-13 150V70a13 13 0 0 1 26 0v80z"; fill: art.a.vSoft }
                    }
                }
                Repeater { model: [48, 172, 324]; delegate: VirusBug { required property int modelData; cx: modelData; cy: 122; size: 0.8 } }
            }
            Row {
                id: names
                // (each name under its gate: they stand 152 apart in 800)
                anchors.horizontalCenter: parent.horizontalCenter
                y: art.y + art.height + 10
                readonly property real each: 152 * art.unit
                height: childrenRect.height
                Repeater {
                    model: [{ t: qsTr("Bad sites"), s: qsTr("Blocked for every app") }, { t: qsTr("The check"), s: qsTr("When you ask"), own: true }, { t: qsTr("Lockers"), s: qsTr("An app sees only what you let it") },
                            { t: qsTr("Sealed system"), s: qsTr("Zirah itself can’t be changed") }, { t: qsTr("Older versions"), s: qsTr("Your files, back for 30 days") }]
                    delegate: Column {
                        required property var modelData
                        width: names.each
                        spacing: 2
                        Text { x: 4; width: parent.width - 8; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: modelData.t; color: modelData.own ? VirusLook.vInk : view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                        Text { x: 4; width: parent.width - 8; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: modelData.s; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
        }

        // ---- the checker isn't here: what it is, and getting it ----
        Card {
            visible: !Viruses.here
            width: parent.width
            SettingRow {
                title: Viruses.busy ? qsTr("Fetching the checker and its list…") : qsTr("The checker isn’t here")
                subtitle: Viruses.offered || Viruses.busy ? qsTr("ClamAV and its list of known viruses: %1 to download, once. It runs only when you ask, on this computer only.").arg(Viruses.firstSize)
                                         : qsTr("There’s no add-on of it for this Zirah. The other four gates are there without it.")
                divider: false
                // (a Row: it leaves out the one that isn't shown)
                Row {
                    PushButton { visible: Viruses.offered && !Viruses.busy; height: 30; primary: true; text: qsTr("Get it"); onClicked: Viruses.get() }
                    ProgressLine { visible: Viruses.busy; width: 160; name: qsTr("Fetching the checker and its list…"); value: Viruses.progress }
                }
            }
        }

        Item {
            visible: Viruses.here
            width: parent.width
            height: view.wide ? Math.max(settings.implicitHeight, lastCard.implicitHeight) : lastCard.y + lastCard.implicitHeight
            Card {
                id: settings
                width: view.wide ? Math.round((parent.width - 12) * 0.535) : parent.width
                height: view.wide ? parent.height : implicitHeight
                SettingRow {
                    title: qsTr("The list of known viruses")
                    subtitle: Viruses.listLine + (Viruses.listOld ? ". " + qsTr("That’s old: fetch a new one.") : "")
                    Row {
                        PushButton { visible: !Viruses.busy; height: 30; text: qsTr("Fetch now"); onClicked: Viruses.fetchList() }
                        ProgressLine { visible: Viruses.busy; width: 110; name: qsTr("The list of known viruses"); value: Viruses.progress }
                    }
                }
                SettingRow {
                    title: qsTr("Check downloaded programs")
                    subtitle: qsTr("When you open one. Takes a few seconds")
                    Toggle { name: qsTr("Check downloaded programs"); checked: Viruses.programs; onToggled: (on) => Viruses.programs = on }
                }
                SettingRow {
                    title: qsTr("Offer to check USB sticks")
                    subtitle: qsTr("A notification when you plug one in")
                    Toggle { name: qsTr("Offer to check USB sticks"); checked: Viruses.sticks; onToggled: (on) => Viruses.sticks = on }
                }
                SettingRow {
                    title: qsTr("Locked away")
                    subtitle: Viruses.away.length === 0 ? qsTr("Nothing. A known virus you lock away is kept here for 30 days") : Viruses.away.length === 1 ? qsTr("1 file nobody can open") : qsTr("%1 files nobody can open").arg(Viruses.away.length)
                    PushButton { visible: Viruses.away.length > 0; height: 30; text: qsTr("Show"); onClicked: view.page.go("viruses/away") }
                }
                SettingRow {
                    title: Viruses.sizeLine
                    divider: false
                    PushButton {
                        height: 30; enabled: !Viruses.busy; text: qsTr("Remove…")
                        onClicked: view.host.confirm.ask(qsTr("Remove the checker?"), qsTr("The checker and its list go. What’s locked away stays until its 30 days are over, and the other four gates stay as they are."), qsTr("Remove"), () => Viruses.remove())
                    }
                }
            }
            Card {
                id: lastCard
                x: view.wide ? settings.width + 12 : 0
                y: view.wide ? 0 : settings.implicitHeight + 12
                width: parent.width - x
                height: view.wide ? parent.height : implicitHeight
                Item {
                    width: parent.width; height: 46
                    Text { x: 16; anchors.verticalCenter: parent.verticalCenter; text: qsTr("The last checks"); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
                    LinkText { visible: Viruses.checks.length > 0; anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } font.pixelSize: Theme.fs(12); text: qsTr("Forget them"); onClicked: Viruses.forget() }
                }
                Text {
                    visible: Viruses.checks.length === 0
                    x: 16; width: parent.width - 32; bottomPadding: 18
                    wrapMode: Text.Wrap; lineHeight: 1.2
                    text: qsTr("None yet. Right-click a file, a folder or a USB stick in Files and choose Check for viruses.")
                    color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Repeater {
                    model: Viruses.checks.slice(0, 5)
                    delegate: Item {
                        id: row
                        required property var modelData
                        readonly property var look: modelData.kind === "drive" ? { path: VirusLook.icons.usb, hue: VirusLook.violet } : modelData.kind === "folder" ? { path: VirusLook.icons.folder, hue: VirusLook.amber } : VirusLook.fileIcon(modelData.name)
                        width: parent.width; height: Math.max(56, words.implicitHeight + 20)
                        Rectangle { width: parent.width; height: 1; color: view.c.divider }
                        IconBox { id: pic; x: 16; anchors.verticalCenter: parent.verticalCenter; size: 32; path: row.look.path; hue: row.modelData.bad ? VirusLook.red : row.look.hue }
                        TwoLines { id: words; anchors { left: pic.right; leftMargin: 12; right: end.left; rightMargin: 10; verticalCenter: parent.verticalCenter } one: true; middle: true; titleSize: 13; textSize: 12; title: row.modelData.name; text: row.modelData.when }
                        Text { id: end; anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } text: row.modelData.result; color: row.modelData.bad ? VirusLook.badInk : view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    }
                }
            }
        }
        LinkText { text: qsTr("How the virus check works"); onClicked: Viruses.how() }
    }
}
