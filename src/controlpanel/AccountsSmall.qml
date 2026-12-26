import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import Zirah.Pim
import "Paint.js" as Paint
import "AccountsParts.js" as P

// Accounts' small sheets: a calendar on the web (by its link, read-only,
// fetched twice a day), a calendar or address book kept only on this
// computer, the country for built-in holidays, and typing an app password
// again for an account that needs it.
NetSheet {
    id: sheet
    cardWidth: mode === "holidays" ? 620 : 540
    property string mode: "webcal"        // webcal, local, holidays, password
    property var account: null
    property string country: ""
    property string picked: ""
    property bool book: false
    property string color: "#2563EB"
    property var countries: []
    property bool busy: false
    property string error: ""
    signal done(string words)
    readonly property var swatches: ["#2563EB", "#7C3AED", "#16A34A", "#DB2777", "#0891B2", "#D97706", "#DC2626", "#0F766E"]
    readonly property var swatchNames: [qsTr("Blue"), qsTr("Purple"), qsTr("Green"), qsTr("Pink"), qsTr("Cyan"), qsTr("Orange"), qsTr("Red"), qsTr("Teal")]
    readonly property var hueInfo: ({ webcal: ["#E11D48", P.icon.calendar], local: ["#0F766E", P.icon.computer],
                                      holidays: ["#D97706", P.icon.star], password: ["#6366F1", P.icon.key] })[mode] || ["#64748B", P.icon.key]
    component Label: Text { color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; topPadding: 2 }
    component Small: Text { width: parent ? parent.width : 0; wrapMode: Text.Wrap; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }

    function openFor(m, acc) {
        mode = m
        account = acc
        error = ""; busy = false
        linkField.text = ""; nameField.text = ""; nameLocal.text = ""; passwordField.text = ""; searchField.text = ""
        book = false
        color = swatches[0]
        picked = country
        if (m === "holidays") Pim.ask("countries", {}, (r) => { sheet.countries = r.countries || []; if (!sheet.picked) sheet.picked = r.guess || "" })
        open = true
    }
    function finish(r, words) {
        busy = false
        if (r.error) { error = r.error; return }
        open = false
        done(words)
    }
    function go() {
        error = ""
        busy = true
        if (mode === "webcal") {
            const link = linkField.text.trim()
            Pim.ask("subscribe", { url: link, name: nameField.text.trim() || P.hostOf(link) },
                    (r) => sheet.finish(r, qsTr("Subscribed. Its events come in a moment; it’s checked twice a day.")))
        } else if (mode === "local") {
            const name = nameLocal.text.trim() || (book ? qsTr("Here only") : qsTr("Personal"))
            Pim.ask("newCalendar", { kind: book ? "contacts" : "calendar", name: name, color: color },
                    (r) => sheet.finish(r, book ? qsTr("The address book “%1” is on this computer now.").arg(name) : qsTr("The calendar “%1” is on this computer now.").arg(name)))
        } else if (mode === "holidays") {
            const name = (countries.find((x) => x.code === picked) || {}).name || ""
            Pim.ask("setHolidays", { country: picked },
                    (r) => sheet.finish(r, picked ? qsTr("Holidays in %1 are in Calendar now. Nothing went online.").arg(name) : qsTr("No holidays are shown now.")))
        } else if (mode === "password" && account) {
            Pim.ask("keepSecret", { account: account.id, key: "password", secret: passwordField.text },
                    (r) => sheet.finish(r, qsTr("The new password is in your keyring. Syncing %1…").arg(account.email || account.label)))
        }
    }
    readonly property bool ready: !busy && (mode === "webcal" ? /^(webcal|https):\/\/[^\s]+$/i.test(linkField.text.trim())
                                           : mode === "password" ? passwordField.text !== ""
                                           : mode === "holidays" ? countries.length > 0 : true)

    Row {
        width: parent.width
        spacing: 12
        NetIconBox { width: 38; hue: sheet.hueInfo[0]; path: sheet.hueInfo[1] }
        Column {
            width: parent.width - 50
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                text: ({ webcal: qsTr("A calendar on the web"), local: qsTr("On this computer only"), holidays: qsTr("Holidays"),
                         password: qsTr("Type the app password again") })[sheet.mode] || ""
                color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: sheet.mode === "webcal" ? qsTr("A school’s term dates, a team’s fixtures, any calendar with a link. Read-only; checked twice a day.")
                      : sheet.mode === "local" ? qsTr("No account and nothing synced. Kept on this computer’s encrypted disk, and in Backup.")
                      : sheet.mode === "holidays" ? qsTr("Public holidays, worked out on this computer: nothing goes online.")
                      : sheet.account ? qsTr("For %1 (%2)").arg(sheet.account.email || sheet.account.label).arg(P.kind(sheet.account.kind).label) : ""
                color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }

    // ---- a calendar by link
    Column {
        visible: sheet.mode === "webcal"
        width: parent.width
        spacing: 6
        Label { text: qsTr("Link") }
        DialogField { id: linkField; width: parent.width; mono: true; placeholder: "webcal://example.com/term-dates.ics"; name: qsTr("Link"); onAccepted: if (sheet.ready) sheet.go() }
        Label { text: qsTr("Name (shown in Calendar)") }
        DialogField { id: nameField; width: parent.width; placeholder: P.hostOf(linkField.text) || qsTr("Oakfield term dates"); name: qsTr("Name") }
        Small { text: qsTr("Zirah fetches the file from that site twice a day (only https). The site sees that something fetched it, nothing more. To copy a file in once instead, open it in Calendar.") }
    }

    // ---- kept here only
    Column {
        visible: sheet.mode === "local"
        width: parent.width
        spacing: 8
        Segmented {
            itemHeight: 28; fontSize: 12.5
            options: [{ value: false, label: qsTr("A calendar") }, { value: true, label: qsTr("An address book") }]
            current: sheet.book
            onPicked: (v) => sheet.book = v
        }
        Label { text: qsTr("Name") }
        DialogField {
            id: nameLocal
            width: parent.width
            placeholder: sheet.book ? qsTr("Family") : qsTr("Gym")
            name: qsTr("Name")
        }
        Label { visible: !sheet.book; text: qsTr("Colour") }
        Row {
            visible: !sheet.book
            spacing: 8
            Repeater {
                model: sheet.swatches
                delegate: Rectangle {
                    id: swatch
                    required property var modelData
                    required property int index
                    width: 24; height: 24
                    radius: sheet.c.square ? 0 : 12
                    color: sheet.c.mono ? sheet.c.bg : modelData
                    border.width: sheet.color === modelData ? 3 : (sheet.c.mono ? 1 : 0)
                    border.color: sheet.color === modelData ? sheet.c.text : sheet.c.text
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: sheet.swatchNames[index] || modelData
                    Accessible.checked: sheet.color === modelData
                    MouseArea { id: swatchMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sheet.color = swatch.modelData }
                    HoverTip { target: swatch; hovered: swatchMouse.containsMouse; text: sheet.swatchNames[swatch.index] || swatch.modelData }
                }
            }
        }
    }

    // ---- holidays: the country
    Column {
        visible: sheet.mode === "holidays"
        width: parent.width
        spacing: 8
        DialogField { id: searchField; width: parent.width; search: true; placeholder: qsTr("Search countries"); name: qsTr("Search countries") }
        Rectangle {
            width: parent.width
            height: 260
            radius: sheet.c.radius
            color: sheet.c.card
            border.width: 1; border.color: sheet.c.cardBorder
            clip: true
            ListView {
                id: countryList
                anchors.fill: parent; anchors.margins: 4
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: [{ code: "", name: qsTr("No holidays") }].concat(sheet.countries.filter((x) => searchField.text === "" || x.name.toLowerCase().indexOf(searchField.text.toLowerCase()) >= 0))
                delegate: Rectangle {
                    required property var modelData
                    width: countryList.width
                    height: 30
                    radius: sheet.c.square ? 0 : 6
                    readonly property bool on: sheet.picked === modelData.code
                    color: on ? (sheet.c.mono ? sheet.c.text : Paint.alpha(sheet.c.accent, 0.14)) : countryMouse.containsMouse ? sheet.c.hover : "transparent"
                    Text {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        text: modelData.name + (modelData.code ? "  ·  " + modelData.code : "")
                        color: parent.on && sheet.c.mono ? sheet.c.bg : sheet.c.text
                        font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: parent.on ? Font.DemiBold : Font.Normal
                    }
                    PathIcon { visible: parent.on; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.6; color: sheet.c.mono ? sheet.c.bg : sheet.c.accent; path: P.icon.check }
                    MouseArea { id: countryMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sheet.picked = modelData.code }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.name
                    Accessible.checked: on
                }
            }
            ScrollBar { flickable: countryList; anchors.right: parent.right; anchors.rightMargin: 2; y: 4; height: parent.height - 8 }
        }
        Small { text: qsTr("Fixed days, days counted from Easter and each country’s rule for a holiday on a weekend. Holidays that follow the moon are marked “expected”: the real day may be a day either side.") }
    }

    // ---- the password again
    Column {
        visible: sheet.mode === "password"
        width: parent.width
        spacing: 6
        Label { text: qsTr("App password") }
        DialogField { id: passwordField; width: parent.width; secret: true; mono: true; name: qsTr("App password"); onAccepted: if (sheet.ready) sheet.go() }
        Small {
            text: !sheet.account ? "" : sheet.account.kind === "icloud" ? qsTr("Make a new one at account.apple.com: Sign-In and Security › App-Specific Passwords. Never your Apple Account password.")
                  : sheet.account.kind === "fastmail" ? qsTr("Make a new one in Fastmail: Settings › Privacy & Security › App passwords.")
                  : qsTr("Make a new one on your server (Nextcloud: Settings › Security › Devices & sessions). It goes straight to your keyring.")
        }
    }

    Text {
        visible: sheet.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: sheet.error
        color: sheet.c.mono ? sheet.c.text : Paint.hue("#D97706", sheet.t, sheet.c).ink
        font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
    }

    Item {
        width: parent.width
        height: goButton.height
        Row {
            anchors.right: parent.right
            spacing: 8
            DialogButton { text: qsTr("Cancel"); onClicked: sheet.close() }
            DialogButton {
                id: goButton
                primary: true
                enabled: sheet.ready
                text: ({ webcal: qsTr("Subscribe"), local: qsTr("Make it"), holidays: qsTr("Use these"), password: qsTr("Keep it") })[sheet.mode] || qsTr("OK")
                onClicked: sheet.go()
            }
        }
    }
}
