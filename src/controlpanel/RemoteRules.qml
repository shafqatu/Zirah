import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Control Panel › Remote access › Remote desktop: Zirah Remote's rules for
// work (src/remote/CONTRACT.md "Rules"; the canvas boards W9 and A13). What
// may go across, each way its own (printing, files and copying from the
// Zirah, sound; files and copying to it, the microphone), who pairs apps,
// where the log goes, and the company's signed file: a rule it sets is
// greyed here, "Set by your company". Turning a part off stops it at once
// for anyone connected; turning one on is for connections from then, and
// asks for an administrator's password, as more always does. Everything
// in it comes from the security service (desktop.rules), changed through it.
//
// Its own file, called from one line of the page, with nothing of the
// page's: it moves with Remote desktop wherever that goes.
Column {
    id: rules
    property var desk: ({})               // the security service's Remote().desktop
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var r: rules.desk.rules ? rules.desk.rules : ({})
    readonly property var set: rules.r.set ? rules.r.set : []
    readonly property var company: rules.r.company ? rules.r.company : ({})
    readonly property var log: rules.r.log ? rules.r.log : ({})
    readonly property bool companyOn: rules.company.inForce === true
    readonly property bool companyRefused: (rules.company.why || "") !== ""
    property bool typingLog: false        // "Send the log to" is being typed
    property bool typingKey: false        // the company's key is being typed
    width: parent ? parent.width : 0
    spacing: 10

    function bySet(name) { return rules.set.indexOf(name) >= 0 }
    function on(name) { return rules.r[name] === true }

    // ---- the heading: what this is, and whose rules they are ----
    Item {
        width: parent.width
        height: 1
        Rectangle { width: parent.width; height: 1; color: rules.c.divider }
    }
    Row {
        width: parent.width
        spacing: 10
        PathIcon { id: headIcon; size: 18; color: rules.c.text; anchors.verticalCenter: parent.verticalCenter
                   path: "M12 3l7 3v5c0 4.5-3 8-7 10-4-2-7-5.5-7-10V6z M9 12l2 2 4-4" }
        Column {
            width: parent.width - headIcon.width - 10 - (companyPill.visible ? companyPill.width + 10 : 0)
            spacing: 2
            Text { textFormat: Text.PlainText; text: qsTr("Rules for work"); color: rules.c.text; font.family: rules.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap
                   text: qsTr("What Zirah Remote lets across, for everyone who connects to this Zirah.")
                   color: rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(12) }
        }
        RulePill {
            id: companyPill
            visible: rules.companyOn
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Set by %1").arg(rules.company.name || qsTr("your company"))
            kind: "ok"
        }
    }
    // Its rules couldn't be read (remote-work.json damaged): what's off, and
    // where the file is kept (the security service's remotework.cpp readWork)
    Rectangle {
        visible: (rules.r.damaged || 0) > 0
        width: parent.width
        height: damagedCol.implicitHeight + 16
        radius: rules.c.square ? 0 : 8
        color: rules.c.mono ? "transparent" : Qt.alpha(rules.c.warn, 0.12)
        border.width: rules.c.mono ? 1 : 0; border.color: rules.c.text
        Column {
            id: damagedCol
            x: 10; y: 8
            width: parent.width - 20
            spacing: 3
            Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap
                   text: qsTr("The rules for work couldn’t be read")
                   color: rules.c.text; font.family: rules.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap
                   text: qsTr("So this Zirah’s own rules turn every part off, let only administrators pair apps and send the log nowhere, until an administrator sets them again.")
                   color: rules.c.text; font.family: rules.t.font; font.pixelSize: Theme.fs(12) }
            Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.WrapAnywhere
                   visible: (rules.r.damagedFile || "") !== ""
                   text: qsTr("The file that couldn’t be read is kept as %1.").arg(rules.r.damagedFile || "")
                   color: rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(11) }
        }
    }

    // ---- what may go across: each way its own (the board A13), in two rows:
    // what leaves the Zirah for people's own computers, and what comes to it ----
    Text { textFormat: Text.PlainText; width: parent.width; elide: Text.ElideRight
           text: qsTr("To people’s own computers"); color: rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
    Row {
        id: parts
        width: parent.width
        spacing: 8
        // (four a row, in both rows: the same size everywhere, as tall as the
        // tallest of either row)
        readonly property real each: (width - spacing * 3) / 4
        readonly property real most: rules.tallest(parts)
        readonly property real tall: Math.max(most, partsTo.most)
        Repeater {
            model: [
                { name: "printing", label: qsTr("Printing on people’s own computers"), hint: qsTr("Pages printed here come out there"),
                  path: "M7 9V3h10v6 M5 9h14v8H5z M8 14h8v7H8z" },
                { name: "filesFrom", label: qsTr("Files from the Zirah to people’s computers"), hint: qsTr("Send to, in Files"),
                  path: "M6 3h8l4 4v14H6z M14 3v4h4 M9 14h6 M13 11.5l2.5 2.5-2.5 2.5" },
                { name: "copyFrom", label: qsTr("Copy from the Zirah"), hint: qsTr("Text and pictures copied here"),
                  path: "M9 3.5h6v3H9z M7 5H5v15.5h14V5h-2 M9 13.5h6 M13 11l2.5 2.5L13 16" },
                { name: "sound", label: qsTr("Sound"), hint: qsTr("Plays on the other computer"),
                  path: "M4 9h4l5-4v14l-5-4H4z M16.5 9.5a3.5 3.5 0 0 1 0 5 M19 7a7 7 0 0 1 0 10" }
            ]
            delegate: PartTile { width: parts.each }
        }
    }
    Text { textFormat: Text.PlainText; width: parent.width; elide: Text.ElideRight
           text: qsTr("To the Zirah"); color: rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
    Row {
        id: partsTo
        width: parent.width
        spacing: parts.spacing
        readonly property real most: rules.tallest(partsTo)
        Repeater {
            model: [
                { name: "filesTo", label: qsTr("Files to the Zirah"), hint: qsTr("Dropped on Zirah Remote’s window"),
                  path: "M6 3h8l4 4v14H6z M14 3v4h4 M15 14H9 M11 11.5L8.5 14l2.5 2.5" },
                { name: "copyTo", label: qsTr("Copy to the Zirah"), hint: qsTr("Text and pictures copied there"),
                  path: "M9 3.5h6v3H9z M7 5H5v15.5h14V5h-2 M15 13.5H9 M11 11l-2.5 2.5L11 16" },
                { name: "microphone", label: qsTr("Microphone"), hint: qsTr("Still off until asked, each time"),
                  path: "M9 4.5a3 3 0 0 1 6 0v6.5a3 3 0 0 1-6 0z M5.5 11a6.5 6.5 0 0 0 13 0 M12 17.5V21" }
            ]
            delegate: PartTile { width: parts.each }
        }
    }
    // What the switches can't stop, plainly (the board A13)
    Text { textFormat: Text.PlainText
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("Text and pictures can still leave by copying: turn “Copy from the Zirah” off too if nothing may leave. With “Copy to the Zirah” off, typing still brings text in. Remote login (SSH) can copy files whenever it’s on. Programs on the Zirah that reach other computers, such as mail, the browser, cloud drives or Nearby Share, can send files too: the firewall’s app rules decide those. Nobody can stop a screenshot or a photo of the screen.")
        color: rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(11.5)
    }
    Text { textFormat: Text.PlainText
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("Turned off, a part stops at once for anyone connected. Turned on, it’s for connections from then, and asks for an administrator’s password.")
        color: rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(11.5)
    }

    // ---- who pairs apps ----
    RuleRow {
        label: qsTr("Who pairs apps")
        Segmented {
            itemHeight: 24; fontSize: 11.5
            options: [{ label: qsTr("Administrators"), value: true }, { label: qsTr("The person signed in"), value: false }]
            current: rules.r.adminPairs !== false
            enabled: !Sharing.busy && !rules.bySet("adminPairs")
            onPicked: (v) => Sharing.setRule("adminPairs", v)
        }
        Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap
               text: rules.bySet("adminPairs") ? qsTr("Set by your company.")
                     : rules.r.adminPairs !== false ? qsTr("Pairing an app asks for an administrator’s password.")
                     : qsTr("Pairing an app asks for the password of the person signed in here. Back to administrators asks for an administrator’s password.")
               color: rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(11.5) }
    }

    // ---- where the log goes ----
    RuleRow {
        id: logRow
        label: qsTr("Send the log to")
        readonly property string to: rules.r.logTo || ""
        readonly property string sendState: rules.log.state || "off"
        readonly property string typedWhy: Sharing.logToWhy(logField.text)
        // Not typing: where it goes, and whether it gets there
        Row {
            visible: !rules.typingLog
            width: parent.width
            spacing: 10
            Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter
                   text: logRow.to !== "" ? logRow.to : qsTr("Nowhere: it stays in Security Center")
                   color: rules.c.text; font.family: logRow.to !== "" ? rules.t.monoFont : rules.t.font; font.pixelSize: Theme.fs(12.5) }
            RulePill {
                visible: logRow.to !== ""
                anchors.verticalCenter: parent.verticalCenter
                text: logRow.sendState === "up" ? qsTr("Reaching it")
                      : logRow.sendState === "connecting" ? qsTr("Connecting…")
                      : qsTr("Not reaching it")
                kind: logRow.sendState === "up" ? "ok" : logRow.sendState === "connecting" ? "none" : "warn"
            }
        }
        Text { textFormat: Text.PlainText
            visible: !rules.typingLog && logRow.to !== "" && logRow.sendState !== "up" && logRow.sendState !== "connecting"
            width: parent.width; wrapMode: Text.Wrap
            readonly property string why: rules.log.why || ""
            text: (logRow.sendState === "none" ? qsTr("Its name has no address on this network.")
                   : why === "refused" ? qsTr("It refused the connection.")
                   : why === "time" ? qsTr("It didn’t answer.")
                   : why === "closed" ? qsTr("It closed the connection.")
                   : why === "certificate" ? qsTr("Its certificate isn’t one this computer trusts for that name.")
                   : why === "tls" ? qsTr("The secure connection to it failed.")
                   : why === "unreachable" ? qsTr("It can’t be reached from this network.")
                   : qsTr("It can’t be reached just now."))
                  + " " + ((rules.log.held || 0) === 1 ? qsTr("1 line waits here.") : qsTr("%1 lines wait here.").arg(rules.log.held || 0))
            color: rules.c.warn; font.family: rules.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text { textFormat: Text.PlainText
            visible: !rules.typingLog && (rules.log.dropped || 0) > 0
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("%1 of the oldest lines were dropped while it couldn’t be reached: at most 1000 wait.").arg(rules.log.dropped || 0)
            color: rules.c.warn; font.family: rules.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Row {
            visible: !rules.typingLog && !rules.bySet("logTo")
            spacing: 16
            RuleLink { text: logRow.to !== "" ? qsTr("Change…") : qsTr("Send it to a log server…")
                       onClicked: { logField.text = logRow.to; rules.typingLog = true; logField.input.forceActiveFocus() } }
            RuleLink { visible: logRow.to !== ""; text: qsTr("Stop sending"); danger: true; onClicked: Sharing.setRule("logTo", "") }
        }
        // Typing: the server's address
        Field {
            id: logField
            visible: rules.typingLog
            width: parent.width
            mono: true
            placeholder: "logs.example.com"
            name: qsTr("The log server’s address")
            warn: logRow.typedWhy !== ""
            input.maximumLength: 262
            onAccepted: if (logRow.typedWhy === "" && logField.text.trim() !== "") { rules.typingLog = false; Sharing.setRule("logTo", logField.text.trim()) }
            Keys.onEscapePressed: rules.typingLog = false
        }
        Row {
            visible: rules.typingLog
            spacing: 10
            PushButton { fontSize: 12; primary: true; text: qsTr("Send it there")
                         enabled: !Sharing.busy && logField.text.trim() !== "" && logRow.typedWhy === ""
                         onClicked: { rules.typingLog = false; Sharing.setRule("logTo", logField.text.trim()) } }
            PushButton { fontSize: 12; text: qsTr("Cancel"); onClicked: rules.typingLog = false }
        }
        Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap
               text: rules.typingLog && logRow.typedWhy !== "" ? logRow.typedWhy
                     : rules.bySet("logTo") ? qsTr("Set by your company.")
                     : qsTr("Your company’s syslog server, over TLS, port 6514 unless you add another. It gets who came in, from which computer, when and for how long, and what kind of thing went across and its size: never what was in it. Changing where it goes asks for an administrator’s password.")
               color: rules.typingLog && logRow.typedWhy !== "" ? rules.c.warn : rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(11.5) }
    }

    // ---- the company's signed file, for many Zirahs at once ----
    RuleRow {
        id: fileRow
        label: qsTr("For many Zirahs")
        readonly property bool keySet: (rules.company.key || "") !== ""
        readonly property string keyWhy: Sharing.companyKeyWhy(keyField.text)
        Text { textFormat: Text.PlainText
            width: parent.width; wrapMode: Text.Wrap
            text: rules.companyOn ? qsTr("%1’s rules, number %2, taken %3.").arg(rules.company.name || qsTr("Your company"))
                                        .arg(rules.company.serial || 0).arg(Sharing.when(rules.company.since || 0))
                  : rules.company.state === "no-key" ? qsTr("A rules file is in /etc/zirah/remote, but this Zirah has no company key to check it with.")
                  : fileRow.keySet ? qsTr("This Zirah takes rules signed with your company’s key, from /etc/zirah/remote.")
                  : qsTr("The same rules as a file signed with your company’s key, copied to every Zirah. A rule it sets can’t be changed here.")
            color: rules.c.text; font.family: rules.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Text { textFormat: Text.PlainText
            visible: rules.companyOn && (rules.company.forget || 0) > 0
            width: parent.width; wrapMode: Text.Wrap
            text: (rules.company.forget || 0) === 1 ? qsTr("It forgets 1 app on every Zirah: that app can’t connect.")
                  : qsTr("It forgets %1 apps on every Zirah: those apps can’t connect.").arg(rules.company.forget || 0)
            color: rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text { textFormat: Text.PlainText
            visible: rules.companyOn && (rules.company.unknown || []).length > 0
            width: parent.width; wrapMode: Text.WrapAnywhere
            text: qsTr("Left out, not rules this Zirah knows: %1").arg((rules.company.unknown || []).join(", "))
            color: rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(11.5)
        }
        // Refused: why, and what's in force instead
        Rectangle {
            visible: rules.companyRefused
            width: parent.width
            height: refusedCol.implicitHeight + 16
            radius: rules.c.square ? 0 : 8
            color: rules.c.mono ? "transparent" : Qt.alpha(rules.c.warn, 0.12)
            border.width: rules.c.mono ? 1 : 0; border.color: rules.c.text
            Column {
                id: refusedCol
                x: 10; y: 8
                width: parent.width - 20
                spacing: 3
                readonly property string s: rules.company.state || ""
                Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap
                       text: qsTr("Your company’s newest rules weren’t taken")
                       color: rules.c.text; font.family: rules.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap
                       text: (refusedCol.s === "bad-signature" ? qsTr("They aren’t signed with your company’s key.")
                              : refusedCol.s === "no-signature" ? qsTr("Their signature, rules.json.sig, isn’t there.")
                              : refusedCol.s === "bad-key" ? qsTr("The company’s key or its folder can’t be trusted.")
                              : refusedCol.s === "broken" ? qsTr("The file is broken.")
                              : refusedCol.s === "older" ? qsTr("Their number is lower than the rules taken before.")
                              : refusedCol.s === "reused" ? qsTr("Their number was used before for other rules.")
                              : qsTr("They can’t be read."))
                             + " " + (rules.companyOn ? qsTr("The rules taken before stay in force.") : qsTr("This Zirah’s own rules are in force."))
                       color: rules.c.text; font.family: rules.t.font; font.pixelSize: Theme.fs(12) }
                // (the service's own words, with the file's names: for whoever made the file)
                Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.WrapAnywhere; text: rules.company.why || ""
                       color: rules.c.muted; font.family: rules.t.monoFont; font.pixelSize: Theme.fs(11) }
            }
        }
        Text { textFormat: Text.PlainText
            visible: fileRow.keySet && !rules.typingKey
            width: parent.width; wrapMode: Text.WrapAnywhere
            text: qsTr("The key’s fingerprint: %1").arg(rules.company.key || "")
            color: rules.c.muted; font.family: rules.t.monoFont; font.pixelSize: Theme.fs(11)
        }
        Row {
            visible: !rules.typingKey
            spacing: 16
            RuleLink { visible: !fileRow.keySet; text: qsTr("Use a company key…")
                       onClicked: { keyField.text = ""; rules.typingKey = true; keyField.input.forceActiveFocus() } }
            RuleLink { visible: fileRow.keySet; text: qsTr("Stop using the company’s key"); danger: true; onClicked: Sharing.removeCompanyKey() }
            RuleLink { text: qsTr("How"); onClicked: Appearance.openHelp("find:remote-rules") }
        }
        Field {
            id: keyField
            visible: rules.typingKey
            width: parent.width
            mono: true
            placeholder: qsTr("64 digits and letters a to f")
            name: qsTr("The company’s key")
            warn: fileRow.keyWhy !== "" && Sharing.plainKey(keyField.text).length >= 64
            input.maximumLength: 200
            onAccepted: if (fileRow.keyWhy === "" && keyField.text.trim() !== "") { rules.typingKey = false; Sharing.setCompanyKey(keyField.text) }
            Keys.onEscapePressed: rules.typingKey = false
        }
        Row {
            visible: rules.typingKey
            spacing: 10
            PushButton { fontSize: 12; primary: true; text: qsTr("Use it")
                         enabled: !Sharing.busy && Sharing.plainKey(keyField.text).length === 64 && fileRow.keyWhy === ""
                         onClicked: { rules.typingKey = false; Sharing.setCompanyKey(keyField.text) } }
            PushButton { fontSize: 12; text: qsTr("Cancel"); onClicked: rules.typingKey = false }
        }
        Text { textFormat: Text.PlainText; visible: rules.typingKey; width: parent.width; wrapMode: Text.Wrap
               text: fileRow.keyWhy !== "" ? fileRow.keyWhy : qsTr("The key zirah-remote-rules new-key printed. Using it asks for an administrator’s password.")
               color: fileRow.keyWhy !== "" && Sharing.plainKey(keyField.text).length >= 64 ? rules.c.warn : rules.c.muted
               font.family: rules.t.font; font.pixelSize: Theme.fs(11.5) }
    }

    // ---- its own small parts (the page's are its own) ----
    component RuleRow: Item {
        id: rr
        property string label
        default property alias content: rrCol.data
        width: parent ? parent.width : 0
        height: Math.max(rrCol.implicitHeight, rrLabel.implicitHeight + 2) + 14
        Rectangle { width: parent.width; height: 1; color: rules.c.divider }
        Text { textFormat: Text.PlainText; id: rrLabel; y: 9; width: 100; wrapMode: Text.Wrap; text: rr.label; color: rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(12) }
        Column {
            id: rrCol
            x: 110; y: 7
            width: parent.width - 110
            spacing: 5
        }
    }
    // The tallest part's height in a row (each says what it needs)
    function tallest(row) {
        let m = 0
        for (let i = 0; i < row.children.length; ++i)
            if (row.children[i].need !== undefined) m = Math.max(m, row.children[i].need)
        return m
    }
    // One part: its drawing, its name and whether it's on; a click turns it
    // off, or on (which asks for an administrator's password)
    component PartTile: Rectangle {
        id: part
        required property var modelData
        readonly property bool isOn: rules.r[modelData.name] === true
        readonly property bool locked: rules.bySet(modelData.name)
        // (the microphone goes with the sound: no sound, no microphone)
        readonly property bool moot: modelData.name === "microphone" && rules.r.sound !== true
        readonly property real need: partCol.implicitHeight + 20
        height: Math.max(need, parts.tall)
        radius: rules.c.square ? 0 : 10
        color: rules.c.mono ? "transparent" : part.isOn && !part.moot ? Qt.alpha(rules.c.accent, 0.10) : Qt.alpha(rules.c.text, 0.04)
        border.width: rules.c.mono || partMouse.containsMouse ? 1 : 0
        border.color: rules.c.mono ? rules.c.text : rules.c.divider
        opacity: part.locked ? 0.6 : 1
        Accessible.role: Accessible.CheckBox
        Accessible.name: modelData.label
        Accessible.description: partHint.text
        Accessible.checked: part.isOn
        Accessible.checkable: true
        Column {
            id: partCol
            x: 10; y: 10
            width: parent.width - 20
            spacing: 5
            Item {
                width: parent.width
                height: 22
                PathIcon { size: 20; color: part.isOn && !part.moot ? rules.c.accent : rules.c.muted; path: part.modelData.path }
                // (off: struck through, so it reads at a glance)
                Rectangle { visible: !part.isOn; x: -1; y: 10; width: 22; height: 1.5; rotation: -45; color: rules.c.muted; antialiasing: true }
                PathIcon { visible: part.locked; anchors.right: parent.right; size: 13; color: rules.c.muted
                           path: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z" }
            }
            Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                   text: part.modelData.label
                   color: rules.c.text; font.family: rules.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { id: partHint; textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                   text: part.locked ? qsTr("Set by your company") : part.isOn ? part.modelData.hint : qsTr("Off · an administrator turns it back on")
                   color: rules.c.muted; font.family: rules.t.font; font.pixelSize: Theme.fs(11) }
        }
        MouseArea {
            id: partMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: !part.locked && !Sharing.busy
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: Sharing.setRule(part.modelData.name, !part.isOn)
        }
    }
    component RuleLink: Text { textFormat: Text.PlainText
        id: rl
        property bool danger: false
        signal clicked()
        color: danger ? rules.c.bad : rules.c.accent
        font.family: rules.t.font; font.pixelSize: Theme.fs(12.5)
        font.underline: rlMouse.containsMouse
        Accessible.role: Accessible.Button
        Accessible.name: text
        MouseArea { id: rlMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: rl.clicked() }
    }
    component RulePill: Rectangle {
        id: rp
        property string text
        property string kind: "none"        // ok | warn | none
        readonly property color tone: kind === "ok" ? rules.c.ok : kind === "warn" ? rules.c.warn : rules.c.muted
        width: rpRow.implicitWidth + 18; height: 22
        radius: rules.c.square ? 0 : 11
        color: rules.c.mono ? rules.c.bg : Qt.alpha(rp.tone, kind === "none" ? 0.1 : 0.16)
        border.width: rules.c.mono ? 1 : 0; border.color: rules.c.text
        Row {
            id: rpRow
            anchors.centerIn: parent
            spacing: 6
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: rules.c.square ? 0 : 3.5; color: rules.c.mono ? rules.c.text : rp.tone }
            Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: rp.text; color: rules.c.text; font.family: rules.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium }
        }
    }
}
