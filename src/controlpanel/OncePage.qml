import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint
import "NetFormat.js" as F

// Security Center › Just this once (the canvas board OnceKinds, "Every kind"
// and "Settings"; src/once/CONTRACT.md): what a throwaway locker does for each
// kind of file, how often one was used this week, the last ones with what they
// tried (a click opens a row: the sites, what it wrote, started and left), and
// the settings: when Zirah asks first, and what a once-locker may do. The
// ones open now are at the top, with a way to throw them all away. Reached by
// its card in Security Center, by searching, and by security/once (its
// settings: security/once/settings; one entry: security/once/ and its id).
Column {
    id: view
    property var page                        // SecurityPage, for the way back
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tone: AiPaint.tones(t, c)
    readonly property bool wide: width / Theme.textScale > 640
    property string opened: ""               // the row that's open, by its key
    property bool everyRow: false
    readonly property int few: 4

    readonly property var kinds: ({
        windows: { d: F.icons.apps, hue: "#2563EB", one: qsTr("Windows program"),
                   title: qsTr("Windows programs"), files: ".exe .msi", runs: qsTr("Its own Windows, on a drive made for this once"), sees: qsTr("Only the file"), start: qsTr("about 2 s") },
        linux: { d: "M4 7l8-4 8 4v10l-8 4-8-4z M12 11v10 M4 7l8 4 8-4", hue: "#EA580C", one: qsTr("Linux app"),
                 title: qsTr("Linux apps"), files: ".AppImage .deb .rpm .sh", runs: qsTr("A fresh Debian or Fedora box"), sees: qsTr("Only the file"), start: qsTr("about 1 s, packages a little longer") },
        document: { d: AiPaint.icons.doc, hue: "#16A34A", one: qsTr("Document"),
                    title: qsTr("Documents"), files: qsTr("PDF, Office, pictures"), runs: qsTr("Zirah’s own app, sealed"), sees: qsTr("Only the file"), start: qsTr("about 1 s") },
        link: { d: "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1", hue: "#7C3AED", one: qsTr("Link"),
                title: qsTr("Links"), files: qsTr("from Mail or anywhere"), runs: qsTr("A fresh Firefox: no cookies, no passwords"), sees: qsTr("Nothing of yours"), start: qsTr("about 1 s") } })

    // ---- an entry of the diary, in words ----
    function lasted(minutes) {
        return minutes < 0 ? "" : minutes === 0 ? qsTr("under a minute") : minutes < 60 ? qsTr("%1 min").arg(minutes)
             : minutes % 60 === 0 ? qsTr("%1 h").arg(minutes / 60) : qsTr("%1 h %2 min").arg(Math.floor(minutes / 60)).arg(minutes % 60)
    }
    function what(e) { return [kinds[e.kind] ? kinds[e.kind].one : "", lasted(e.minutes)].filter((x) => x !== "").join(" · ") }
    // Amber: it asked for a password, or tried a site and was stopped
    function careful(e) { return e.password || e.stopped > 0 }
    function tried(e) {
        const n = e.sites.length
        if (e.password) return qsTr("asked for a password")
        if (n === 0) return e.online ? qsTr("online for this once") : qsTr("tried nothing")
        if (e.stopped === n) return n === 1 ? qsTr("tried 1 site, stopped") : n === 2 ? qsTr("tried 2 sites, both stopped") : qsTr("tried %n sites, all stopped", "", n)
        if (e.stopped > 0) return (n === 1 ? qsTr("tried 1 site") : qsTr("tried %n sites", "", n)) + " · " + (e.stopped === 1 ? qsTr("1 stopped") : qsTr("%n stopped", "", e.stopped))
        return n === 1 ? qsTr("online for this once: 1 site") : qsTr("online for this once: %n sites", "", n)
    }
    function say(problem) { if (problem !== "" && host) host.toast(problem) }
    function change(key, value) { say(Once.set(key, value)) }

    function showPart(part) {
        if (part === "settings") { if (host) host.scrollToItem(askCard); return }
        const at = Once.diary.findIndex((e) => e.key.startsWith(part + "-"))
        if (at < 0) return
        everyRow = at >= few
        opened = Once.diary[at].key
        if (host) host.scrollToItem(lately)
    }

    Component.onCompleted: Once.refresh()

    component Words: Text {
        textFormat: Text.PlainText           // names of files and sites, which anyone may have made up
        color: view.c.text
        font.family: view.t.font; font.pixelSize: Theme.fs(12)
        wrapMode: Text.Wrap
    }
    component Heading: Words {
        font.pixelSize: Theme.fs(14); font.weight: Font.Bold
        Accessible.role: Accessible.Heading; Accessible.name: text
    }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: view.c.divider }
    // A word that does something
    component Act: Words {
        id: act
        signal activated()
        // (Unix Classic's accent is too pale for words on its grey)
        color: view.c.mono ? view.c.text : view.c.square && !Paint.isDark(view.c) ? Paint.mix(view.c.accent, "#0F172A", 0.4) : view.c.accent
        font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        font.underline: view.c.mono || actMouse.containsMouse || activeFocus
        wrapMode: Text.NoWrap
        activeFocusOnTab: true
        Keys.onReturnPressed: activated()
        Keys.onSpacePressed: activated()
        Accessible.role: Accessible.Button; Accessible.name: text
        MouseArea { id: actMouse; anchors.fill: parent; anchors.margins: -5; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: act.activated() }
    }

    NetHead {
        page: view.page
        crumbs: [{ label: qsTr("Security Center"), view: "" }]
        title: qsTr("Just this once")
        sub: qsTr("Anything opened just this once runs in a locker that sees only it, and is thrown away when it closes.")
    }

    // ---- open now --------------------------------------------------------------------------
    Item {
        visible: Once.running.length > 0
        width: parent.width; height: Math.max(58, nowTexts.implicitHeight + 22)
        OnceMark { anchors.fill: parent; glyph: 0; radius: view.c.radius }
        OnceMark { id: nowMark; x: 12; anchors.verticalCenter: parent.verticalCenter; width: 34; height: 34 }
        Column {
            id: nowTexts
            anchors.left: nowMark.right; anchors.leftMargin: 12
            anchors.right: throwButton.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Words { width: parent.width; text: Once.running.length === 1 ? qsTr("1 open now") : qsTr("%n open now", "", Once.running.length); font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Words { width: parent.width; maximumLineCount: 2; elide: Text.ElideRight; text: Once.running.map((r) => r.name).filter((n) => n !== "").join(", "); color: view.c.mono ? view.c.text : view.c.muted }
        }
        PushButton {
            id: throwButton
            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
            text: Once.running.length === 1 ? qsTr("Throw away") : qsTr("Throw all away")
            onClicked: view.host.confirm.ask(Once.running.length === 1 ? qsTr("Throw it away now?") : qsTr("Throw them all away now?"),
                                             qsTr("What’s open just this once closes, and everything in it goes: nothing it made is kept."), text, () => view.say(Once.throwAll()))
        }
    }

    // ---- every kind ------------------------------------------------------------------------
    Grid {
        id: kindGrid
        width: parent.width
        columns: view.wide ? 4 : 2
        spacing: 10
        property real tallest: 0
        function level() { let h = 0; for (let i = 0; i < kindCards.count; ++i) { const k = kindCards.itemAt(i); if (k) h = Math.max(h, k.need) } tallest = h }
        Repeater {
            id: kindCards
            model: ["windows", "linux", "document", "link"]
            delegate: Rectangle {
                id: kindCard
                required property string modelData
                readonly property var k: view.kinds[modelData]
                readonly property real need: kindColumn.implicitHeight + 28
                onNeedChanged: Qt.callLater(kindGrid.level)
                Component.onCompleted: Qt.callLater(kindGrid.level)
                width: (kindGrid.width - (kindGrid.columns - 1) * kindGrid.spacing) / kindGrid.columns
                height: kindGrid.tallest
                radius: view.c.radius
                color: view.c.card
                border.width: 1; border.color: view.c.cardBorder
                Column {
                    id: kindColumn
                    x: 14; y: 14
                    width: parent.width - 28
                    spacing: 8
                    NetIconBox { width: 38; hue: kindCard.k.hue; path: kindCard.k.d }
                    Column {
                        width: parent.width
                        spacing: 1
                        Heading { width: parent.width; text: kindCard.k.title }
                        Words { width: parent.width; text: kindCard.k.files; color: view.c.muted; font.pixelSize: Theme.fs(11.5) }
                    }
                    Line {}
                    Column {
                        width: parent.width
                        spacing: 6
                        Repeater {
                            model: [[qsTr("Runs in"), kindCard.k.runs], [qsTr("Sees"), kindCard.k.sees], [qsTr("Starts in"), kindCard.k.start]]
                            delegate: Column {
                                required property var modelData
                                width: kindColumn.width
                                Words { width: parent.width; text: modelData[0]; color: view.c.muted }
                                Words { width: parent.width; text: modelData[1] }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- this week, and the last ones ----------------------------------------------------------
    Item {
        id: lately
        width: parent.width
        height: view.wide ? Math.max(weekCard.height, lastCard.height) : lastCard.y + lastCard.height

        Rectangle {
            id: weekCard
            width: view.wide ? 280 : parent.width
            // As tall as the list beside it, as drawn, until the list is opened up
            height: view.wide ? Math.max(236, Math.min(lastCard.height, 330)) : 220
            radius: view.c.radius
            color: view.c.card
            border.width: 1; border.color: view.c.cardBorder
            Column {
                id: weekTexts
                x: 16; y: 14
                width: parent.width - 32
                spacing: 4
                Heading { width: parent.width; text: qsTr("This week") }
                Words {
                    width: parent.width
                    color: view.c.muted; font.pixelSize: Theme.fs(12.5)
                    text: {
                        const n = Once.weekTotal, kept = Once.weekKept
                        if (n === 0) return qsTr("Not used yet this week")
                        if (kept === 0) return n === 1 ? qsTr("Once, nothing left behind") : qsTr("%n times, nothing left behind", "", n)
                        return (n === 1 ? qsTr("Once") : qsTr("%n times", "", n)) + " · " + (kept === 1 ? qsTr("1 file kept") : qsTr("%n files kept", "", kept))
                    }
                }
            }
            OnceWeek {
                x: 16; width: parent.width - 32
                y: weekTexts.y + weekTexts.height + 12
                height: parent.height - y - 14
            }
        }

        Rectangle {
            id: lastCard
            x: view.wide ? weekCard.width + 12 : 0
            y: view.wide ? 0 : weekCard.height + 12
            width: parent.width - x
            height: Math.max(view.wide ? 236 : 0, lastColumn.implicitHeight + (Once.diary.length > 0 ? lastFoot.height : 0))
            radius: view.c.radius
            color: view.c.card
            border.width: 1; border.color: view.c.cardBorder
            Column {
                id: lastColumn
                x: 1
                width: parent.width - 2
                Item {
                    width: parent.width; height: lastTitle.implicitHeight + 21
                    Heading { id: lastTitle; x: 15; y: 12; width: parent.width - 30; text: qsTr("The last ones, and what they tried") }
                }
                // None yet: how to use it
                Column {
                    visible: Once.diary.length === 0
                    width: parent.width
                    spacing: 8
                    Line {}
                    Item { width: 1; height: 10 }
                    OnceMark { anchors.horizontalCenter: parent.horizontalCenter; width: 48; height: 48 }
                    Words { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("Nothing opened just this once yet"); font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                    Words {
                        x: 24; width: parent.width - 48
                        horizontalAlignment: Text.AlignHCenter; color: view.c.muted; font.pixelSize: Theme.fs(12.5)
                        text: qsTr("Not sure about a file? Right-click it and pick Open just this once. What it tried to do is listed here afterwards.")
                    }
                    Item { width: 1; height: 8 }
                }
                Repeater {
                    model: view.everyRow ? Once.diary : Once.diary.slice(0, view.few)
                    delegate: Item {
                        id: row
                        required property var modelData
                        readonly property bool open: view.opened === modelData.key
                        readonly property var mood: view.careful(modelData) ? view.tone.warn : view.tone.ok
                        function turn() { view.opened = open ? "" : modelData.key }
                        width: lastColumn.width
                        height: rowHead.height + (open ? rowMore.implicitHeight + 17 : 0)
                        clip: true
                        Behavior on height { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutCubic } }
                        Item {
                            id: rowHead
                            width: parent.width
                            height: Math.max(52, rowTexts.implicitHeight + 18)
                            activeFocusOnTab: true
                            Keys.onReturnPressed: row.turn()
                            Keys.onSpacePressed: row.turn()
                            Accessible.role: Accessible.Button
                            Accessible.name: row.modelData.name + ", " + view.what(row.modelData) + ", " + view.tried(row.modelData)
                            Accessible.description: row.open ? qsTr("Close the details") : qsTr("What it did")
                            Rectangle { anchors.fill: parent; color: rowMouse.containsMouse || rowHead.activeFocus ? view.c.hover : "transparent" }
                            Line {}
                            Column {
                                id: rowTexts
                                anchors.left: parent.left; anchors.leftMargin: 15
                                anchors.right: rowDot.left; anchors.rightMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                Words { width: parent.width; wrapMode: Text.NoWrap; elide: Text.ElideMiddle; text: row.modelData.name; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                Words { visible: text !== ""; width: parent.width; text: view.what(row.modelData); color: view.c.muted; font.pixelSize: Theme.fs(11.5) }
                            }
                            Rectangle {
                                id: rowDot
                                anchors.right: rowTried.left; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                                width: 8; height: 8; radius: 4
                                // Mono has no amber: hollow when all was quiet
                                color: view.c.mono && !view.careful(row.modelData) ? view.c.bg : row.mood.fill
                                border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                            }
                            Words {
                                id: rowTried
                                anchors.right: rowChevron.left; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, rowHead.width * 0.48)
                                text: view.tried(row.modelData); color: row.mood.ink; font.weight: Font.DemiBold
                            }
                            PathIcon {
                                id: rowChevron
                                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                                size: 13; lineWidth: 2.2; path: AiPaint.icons.chevron; color: view.c.muted
                                rotation: row.open ? 180 : 0
                                Behavior on rotation { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durFast } }
                            }
                            MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: row.turn() }
                        }
                        // What it did, in place
                        Loader {
                            id: rowMore
                            y: rowHead.height + 3
                            x: 15; width: parent.width - 30
                            active: row.open
                            sourceComponent: Component { OnceDetails { owner: view; entry: row.modelData } }
                        }
                    }
                }
                Item {
                    visible: Once.diary.length > view.few
                    width: parent.width; height: 38
                    Line {}
                    Act {
                        anchors.centerIn: parent
                        text: view.everyRow ? qsTr("Show fewer") : qsTr("Show all %n", "", Once.diary.length)
                        onActivated: { view.everyRow = !view.everyRow; view.opened = "" }
                    }
                }
            }
            Item {
                id: lastFoot
                visible: Once.diary.length > 0
                anchors.bottom: parent.bottom
                x: 1; width: parent.width - 2
                height: Math.max(38, footText.implicitHeight + 18)
                Line {}
                Words {
                    id: footText
                    x: 15; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 30 - clearAct.width - 12
                    text: qsTr("Kept here for 30 days, on this computer only."); color: view.c.muted; font.pixelSize: Theme.fs(11.5)
                }
                Act {
                    id: clearAct
                    anchors.right: parent.right; anchors.rightMargin: 15; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Clear the list…"); font.pixelSize: Theme.fs(12)
                    onActivated: view.host.confirm.ask(qsTr("Clear the list?"),
                                                       qsTr("What was opened just this once, and what each one tried, is forgotten. Files you kept stay in Downloads."),
                                                       qsTr("Clear"), () => { view.opened = ""; view.everyRow = false; view.say(Once.clear()) })
                }
            }
        }
    }

    // ---- settings --------------------------------------------------------------------------------
    component SettingsHead: Item {
        property alias text: headText.text
        width: parent ? parent.width : 0; height: headText.implicitHeight + 21
        Heading { id: headText; x: 16; y: 12; width: parent.width - 32 }
        Line { anchors.bottom: parent.bottom }
    }
    Card {
        id: askCard
        width: parent.width
        SettingsHead { text: qsTr("Suggest it, with a question first, for") }
        SettingRow {
            title: qsTr("Programs and apps from the internet")
            subtitle: qsTr("Windows programs, AppImages, packages, scripts")
            Toggle { name: qsTr("Programs and apps from the internet"); checked: Once.askPrograms; onToggled: (on) => view.change("ask.programs", on) }
        }
        SettingRow {
            title: qsTr("Documents with macros")
            subtitle: qsTr("Word, Excel and LibreOffice files that carry small programs")
            Toggle { name: qsTr("Documents with macros"); checked: Once.askMacros; onToggled: (on) => view.change("ask.macros", on) }
        }
        SettingRow {
            title: qsTr("Mail attachments from new senders")
            subtitle: qsTr("Anyone you haven’t written to before")
            Toggle { name: qsTr("Mail attachments from new senders"); checked: Once.askAttachments; onToggled: (on) => view.change("ask.attachments", on) }
        }
        SettingRow {
            title: qsTr("Links in mail from new senders")
            subtitle: qsTr("Asked when you click one")
            divider: false
            Toggle { name: qsTr("Links in mail from new senders"); checked: Once.askLinks; onToggled: (on) => view.change("ask.links", on) }
        }
    }
    Card {
        width: parent.width
        SettingsHead { text: qsTr("Inside a once-locker") }
        SettingRow {
            title: qsTr("The internet")
            subtitle: Once.internet === "off" ? qsTr("Off: “Let it go online” on its window turns it on for that once")
                    : Once.internet === "ask" ? qsTr("Ask: its window asks when it first tries a site") : qsTr("On: online from the start, through the app firewall")
            Segmented {
                options: [{ label: qsTr("Off"), value: "off" }, { label: qsTr("Ask"), value: "ask" }, { label: qsTr("On"), value: "on" }]
                current: Once.internet
                Accessible.name: qsTr("The internet")
                onPicked: (v) => view.change("internet", v)
            }
        }
        SettingRow {
            title: qsTr("Copy and paste")
            subtitle: Once.clipboard === "in" ? qsTr("What you copy can go in; nothing comes out of it") : qsTr("What you copy can go in, and what’s copied inside comes out")
            Segmented {
                options: [{ label: qsTr("Paste in only"), value: "in" }, { label: qsTr("Both ways"), value: "both" }]
                current: Once.clipboard
                Accessible.name: qsTr("Copy and paste")
                onPicked: (v) => view.change("clipboard", v)
            }
        }
        SettingRow {
            title: qsTr("Files it makes")
            subtitle: Once.files === "ask" ? qsTr("Kept ones are checked, then saved to Downloads") : qsTr("Everything it makes goes with it")
            divider: false
            Segmented {
                options: [{ label: qsTr("Ask when it closes"), value: "ask" }, { label: qsTr("Never keep"), value: "never" }]
                current: Once.files
                Accessible.name: qsTr("Files it makes")
                onPicked: (v) => view.change("files", v)
            }
        }
    }
    Words {
        width: parent.width
        color: view.c.muted
        text: qsTr("Right-click › Open just this once works on any file, whatever is set here.")
    }
}
