import QtQuick
import Zirah.Ui
import Zirah.Shell

// Back again (the board LendBack, steps Welcome back and Repair note): what was
// written down while it was lent, on a time line; what the walls stopped; what
// Zirah checked just now; and what to do with the borrower's things. After a
// repair shop: what the shop changed in the computer itself, the add-ons and a
// device still plugged in to keep or not, and the shop's check-up.
Item {
    id: note
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var n: LendDesk.note
    readonly property string who: String(n.name || "")
    readonly property string kind: String(n.kind || "")
    readonly property bool repair: kind === "others" && n.preset === "repair"
    readonly property string me: String(Shell.fullName || Shell.userName).split(" ")[0]
    readonly property var checks: n.checks || ({})
    readonly property var things: n.things || ({})
    // Opened again later (Security Center › Lending, zirah-shell --lend-note): already decided, only to read
    readonly property string decided: String(things.decided || "")
    readonly property bool settled: decided !== ""
    readonly property int files: Number(things.files || 0)
    readonly property double bytes: Number(things.bytes || 0)
    readonly property var rep: n.repair || ({})
    readonly property var tests: (rep.checkup && rep.checkup.tests) || ({})
    readonly property var walls: n.walls || []
    readonly property double since: Number(n.since || 0)
    readonly property double back: Number(n.back || 0) > 0 ? Number(n.back) : since + Number(n.minutes || 0) * 60
    width: 996
    height: col.implicitHeight + 40
    focus: true

    // ---- words ----
    function lasted(m) {
        if (m < 1) return qsTr("under a minute")
        if (m === 1) return qsTr("1 minute")
        if (m < 120) return qsTr("%1 minutes").arg(m)
        if (m < 48 * 60) return qsTr("%1 hours").arg(Math.round(m / 60))
        return qsTr("%1 days").arg(Math.round(m / 1440))
    }
    function when(s) {
        const d = new Date(s * 1000)
        return qsTr("%1 %2", "a day and a time: Today 14:05").arg(Say.day(d, d.getFullYear() !== new Date().getFullYear())).arg(Say.clock(d))
    }
    function clock(s) { return Say.clock(new Date(s * 1000)) }
    function deviceWord(k) {
        return k === "storage" ? qsTr("USB stick")
             : k === "keyboard" || k === "mouse" || k === "hid" || k === "input" || k === "pad" ? qsTr("USB receiver") : qsTr("USB device")
    }

    // What Zirah checked just now: [{tone, text, sub}]
    readonly property var checked: {
        const out = []
        const ck = checks
        if (ck.keyring === false) out.push({ tone: "warn", text: qsTr("Your keyring was opened while it was lent"), sub: qsTr("Change your password in Passwords to be safe") })
        else out.push({ tone: "ok", text: qsTr("Your keyring stayed locked"), sub: "" })
        const opened = Number(ck.filesOpened || 0)
        if (ck.files === false || opened > 0)
            out.push({ tone: "warn", text: opened === 1 ? qsTr("1 of your files was opened") : qsTr("%1 of your files were opened").arg(opened),
                       sub: qsTr("by %1’s account; Security Center › Lending has the record").arg(who) })
        else out.push({ tone: "ok", text: qsTr("None of your files were opened"), sub: qsTr("by %1’s account; the walls keep a record").arg(who) })
        if (Number(ck.looked || 0) > 0)
            out.push({ tone: "info", text: Number(ck.looked) === 1 ? qsTr("%1 looked at 1 file in the folder you shared").arg(who)
                                                                  : qsTr("%1 looked at %n files in the folder you shared", "", Number(ck.looked)).arg(who),
                       sub: qsTr("To look only: nothing in it changed") })
        if (ck.homeOpen === true)
            out.push({ tone: "warn", text: qsTr("Your home folder could be opened by others"), sub: qsTr("Zirah closed it while it was lent, then put it back as it was") })
        if (ck.startup === false || ck.secureBoot === false)
            out.push({ tone: "warn", text: qsTr("Start-up files or Secure Boot changed"), sub: qsTr("Zirah Doctor’s Start-up page says what") })
        else out.push({ tone: "ok", text: qsTr("Start-up files and Secure Boot unchanged"), sub: "" })
        const left = ck.pluggedIn || []
        if (left.length > 0) out.push({ tone: "warn", text: qsTr("Still plugged in: %1").arg(left.join(", ")), sub: qsTr("Zirah asks you about it before it’s let in") })
        else out.push({ tone: "ok", text: qsTr("Nothing new left plugged in"), sub: "" })
        if (ck.apps === false) out.push({ tone: "warn", text: qsTr("Your open apps are gone: the computer restarted while it was lent"), sub: "" })
        else out.push({ tone: "ok", text: qsTr("Your apps are as you left them"), sub: "" })
        return out
    }
    readonly property bool allWell: checked.every(x => x.tone !== "warn" && x.tone !== "bad")

    // ---- the repair shop's ----
    readonly property var batteryNew: {
        const b = tests.battery
        if (!b || !b.before) return null
        const now = Number(b.health), was = Number(b.before.health)
        const cyc = b.before.cycles !== undefined ? Number(b.before.cycles) : -1
        if (!(now >= 0) || !(was >= 0)) return null
        if (now - was < 10 && !(cyc > 0 && Number(b.cycles) >= 0 && Number(b.cycles) < cyc)) return null
        return { now: now, was: was, cycles: cyc }
    }
    readonly property var changed: {
        const out = []
        const b = batteryNew
        if (b) out.push({ tone: "info", text: qsTr("Battery replaced"),
                          sub: b.cycles >= 0 ? qsTr("New battery, %1% health · was %2%, %3 cycles").arg(b.now).arg(b.was).arg(b.cycles)
                                             : qsTr("New battery, %1% health · was %2%").arg(b.now).arg(b.was) })
        for (const f of (rep.firmware || [])) {
            if (f.ok === false) continue
            out.push({ tone: "info", text: qsTr("%1 firmware %2 → %3").arg(f.device || "").arg(f.from || "?").arg(f.to || "?"),
                       sub: qsTr("Updated by the shop. Firmware can’t be undone.") })
        }
        return out
    }
    readonly property var repairChecked: {
        const out = changed.slice()
        const ck = checks
        out.push(ck.startup === false || ck.secureBoot === false
                 ? { tone: "warn", text: qsTr("Start-up files or Secure Boot changed"), sub: qsTr("Zirah Doctor’s Start-up page says what") }
                 : { tone: "ok", text: qsTr("Start-up files and Secure Boot unchanged"), sub: "" })
        const safe = ck.keyring !== false && ck.files !== false && Number(ck.filesOpened || 0) === 0
        out.push(safe ? { tone: "ok", text: qsTr("Your keyring stayed locked; none of your files opened"), sub: "" }
                      : { tone: "warn", text: qsTr("Your keyring or files were opened while it was lent"), sub: qsTr("Security Center › Lending has the record") })
        return out
    }
    readonly property var checkup: {
        const names = { keyboard: qsTr("Keyboard"), battery: qsTr("Battery"), memory: qsTr("Memory test"), disk: qsTr("Disk"),
                        screen: qsTr("Screen"), sound: qsTr("Sound") }
        const out = []
        for (const k of ["keyboard", "battery", "memory", "disk", "screen", "sound"]) {
            const r = tests[k]
            if (!r) continue
            let v = String(r.value || "")
            if (k === "battery" && batteryNew) v = qsTr("New: %1").arg(v)
            else if (r.text && String(r.text).length < 40) v = v + " · " + r.text
            out.push({ name: names[k], tone: String(r.tone || "none"), value: v })
        }
        return out
    }
    readonly property string headLine: {
        if (!repair) return ""
        const changes = changed.length
        const lent = qsTr("Others · Repair shop preset · lent %1 – %2.").arg(when(since)).arg(when(back))
        return lent + " " + (changes === 0 ? qsTr("The shop changed nothing in the computer itself.")
                                : changes === 1 ? qsTr("The shop changed one thing in the computer itself.")
                                : changes === 2 ? qsTr("The shop changed two things in the computer itself.")
                                : qsTr("The shop changed %1 things in the computer itself.").arg(changes))
    }

    // ---- what to decide ----
    property var addonChoice: ({})       // name → keep|remove
    property var deviceChoice: ({})      // name → allow|block
    property string thingsChoice: "throw"
    readonly property var stillIn: settled ? [] : (n.devices || []).filter(d => d.stillIn === true)
    function decideAll(things) {
        const ch = { things: things }
        // The folder's name in the owner's words (zirah-lendd's own is English: CONTRACT.md, Decide)
        if (things === "folder" && who !== "")
            ch.folder = qsTr("%1’s things · %2", "the folder kept for the owner: Alex’s things · 12 Dec").arg(who).arg(Say.day(new Date())).replace(/\//g, "-")
        for (const a of (rep.addons || [])) ch["addon:" + a.name] = addonChoice[a.name] || "keep"
        // A device still plugged in: the question Zirah already asks about it, answered here
        for (const d of stillIn) {
            const verdict = deviceChoice[d.name] || "block"
            for (const q of Security.questions) {
                if (q.source !== "usb") continue
                // (the note's usbId is vendor:product, "0781:5583", as the question's hwId; else by its name)
                const hw = String(d.usbId || "")
                if ((hw !== "" && String(q.hwId || "") === hw) || (hw === "" && q.name === d.name)) {
                    Security.answer(q.id, { verdict: verdict === "allow" ? "allow" : "deny", remember: false })
                    break
                }
            }
        }
        LendDesk.decide(ch)
    }

    component Label: Text {
        color: Theme.c.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
        font.letterSpacing: 0.77; font.capitalization: Font.AllUppercase
        elide: Text.ElideRight
    }
    component CheckRow: Row {
        id: cr
        property string tone: "ok"
        property string text: ""
        property string sub: ""
        property int iconSize: 22
        spacing: 10
        LendStatusIcon { tone: cr.tone; size: cr.iconSize }
        Column {
            width: cr.width - cr.iconSize - 10
            spacing: 1
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: cr.text
                color: cr.tone === "warn" || cr.tone === "bad" ? LendLook.tone(cr.tone).ink : Theme.c.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Text {
                visible: cr.sub !== ""
                width: parent.width
                wrapMode: Text.Wrap
                text: cr.sub
                color: Theme.c.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
    // One thing to decide: an icon, what, and a pair of choices
    component Decide: Item {
        id: dc
        property string icon: ""
        property string title: ""
        property string sub: ""
        property var options: []
        property var current
        // (decided before: the choice, as words)
        property string done: ""
        signal picked(var value)
        height: Math.max(36, dcWords.implicitHeight)
        FxIcon { id: dcIcon; size: 30; iconId: dc.icon; anchors.verticalCenter: parent.verticalCenter }
        Column {
            id: dcWords
            x: 42
            width: parent.width - x - 166
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: dc.title
                color: Theme.c.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: dc.sub
                color: Theme.c.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Segmented {
            visible: dc.done === ""
            width: 154
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            options: dc.options
            current: dc.current
            onPicked: (v) => dc.picked(v)
        }
        LendPill {
            visible: dc.done !== ""
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            tone: "info"
            text: dc.done
        }
    }

    Glass { anchors.fill: parent; kind: "menu"; radius: LendLook.sheetRadius }

    Column {
        id: col
        x: 22; y: 20
        width: parent.width - 44
        spacing: 14

        // Welcome back, Sam · Back from FixIt Repairs
        Item {
            width: parent.width
            height: Math.max(44, headWords.implicitHeight)
            LendKeyBadge { id: badge; size: 44; anchors.verticalCenter: parent.verticalCenter }
            Column {
                id: headWords
                x: badge.width + 14
                width: parent.width - x - (pill.visible ? pill.width + 16 : 0)
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: note.repair ? qsTr("Back from %1").arg(note.who)
                        : note.settled ? qsTr("Lent to %1").arg(note.who) : qsTr("Welcome back, %1").arg(note.me)
                    color: Theme.c.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: note.repair ? note.headLine
                        : note.settled ? qsTr("%1 had your computer for %2, on %3. Here’s what happened.").arg(note.who).arg(note.lasted(Number(note.n.minutes || 0))).arg(note.when(note.since))
                        : qsTr("%1 had your computer for %2. Here’s what happened.").arg(note.who).arg(note.lasted(Number(note.n.minutes || 0)))
                    color: Theme.c.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                }
            }
            LendPill {
                id: pill
                visible: !note.repair
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                tone: note.allWell ? "ok" : "warn"
                icon: note.allWell ? LendLook.checkPath : LendLook.warnPath
                text: note.allWell ? qsTr("Nothing of yours reached") : qsTr("Something to look at")
            }
        }

        // ---- after a friend, a child, a partner ----
        Row {
            visible: !note.repair
            width: parent.width
            spacing: 14
            readonly property real tall: Math.max(lanes.implicitHeight, checkedCard.implicitHeight)
            LendCard {
                id: lanes
                width: parent.width - 268 - 14
                height: parent.tall
                spacing: 8
                Item {
                    width: parent.width; height: 16
                    Label { text: qsTr("Written down while it was lent"); width: parent.width - by.implicitWidth - 12 }
                    Text {
                        id: by
                        anchors.right: parent.right
                        text: qsTr("by Zirah, as it happened")
                        color: Theme.c.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                LendLanes {
                    width: parent.width
                    note: note.n
                    who: note.who
                }
                Column {
                    visible: note.walls.length > 0
                    width: parent.width
                    spacing: 9
                    Rectangle { width: parent.width; height: 1; color: Theme.c.divider }
                    Label {
                        text: note.walls.length === 1 ? qsTr("The walls stopped 1 thing") : qsTr("The walls stopped %1 things").arg(note.walls.length)
                    }
                    Repeater {
                        model: note.walls.slice(0, 6)
                        delegate: CheckRow {
                            required property var modelData
                            width: lanes.inner.width
                            tone: "bad"
                            iconSize: 20
                            // (the service knows the address only: a name when one comes, else "a device at 192.168.1.20")
                            text: modelData.what === "lan" ? (modelData.name ? qsTr("Tried to reach “%1”").arg(modelData.name)
                                                                             : qsTr("Tried to reach a device at %1").arg(modelData.to || ""))
                                : /packagekit|install|flatpak/i.test(String(modelData.action || "")) ? qsTr("A download asked to change the system")
                                : qsTr("Something asked to change the system")
                            sub: modelData.what === "lan" ? qsTr("%1 · your other devices are off while it’s lent").arg(note.clock(modelData.at))
                                                          : qsTr("%1 · refused: no administrator while it’s lent").arg(note.clock(modelData.at))
                        }
                    }
                }
            }
            LendCard {
                id: checkedCard
                width: 268
                height: parent.tall
                spacing: 12
                Label { text: note.settled ? qsTr("Checked when it came back") : qsTr("Checked just now") }
                Repeater {
                    model: note.checked
                    delegate: CheckRow {
                        required property var modelData
                        width: checkedCard.inner.width
                        tone: modelData.tone; text: modelData.text; sub: modelData.sub
                    }
                }
            }
        }

        // ---- after a repair shop ----
        Row {
            visible: note.repair
            width: parent.width
            spacing: 14
            LendCard {
                id: zirahChecked
                width: 330
                spacing: 12
                Label { text: note.settled ? qsTr("Checked by Zirah when it came back") : qsTr("Checked by Zirah just now") }
                Repeater {
                    model: note.repairChecked
                    delegate: CheckRow {
                        required property var modelData
                        width: zirahChecked.inner.width
                        tone: modelData.tone; text: modelData.text; sub: modelData.sub
                    }
                }
            }
            Column {
                width: parent.width - 330 - 14
                spacing: 14
                LendCard {
                    width: parent.width
                    spacing: 10
                    Label { text: qsTr("For you to decide") }
                    Repeater {
                        model: note.rep.addons || []
                        delegate: Decide {
                            required property var modelData
                            width: parent.width
                            icon: "drivers"
                            title: qsTr("%1 add-on").arg(modelData.title || modelData.name)
                            sub: qsTr("Installed by the shop · signed by Zirah")
                            options: [{ label: qsTr("Keep"), value: "keep" }, { label: qsTr("Remove"), value: "remove" }]
                            current: note.addonChoice[modelData.name] || "keep"
                            done: modelData.decided === "remove" ? qsTr("Removed") : modelData.decided ? qsTr("Kept") : ""
                            onPicked: (v) => { const o = Object.assign({}, note.addonChoice); o[modelData.name] = v; note.addonChoice = o }
                        }
                    }
                    Repeater {
                        model: note.stillIn
                        delegate: Decide {
                            required property var modelData
                            readonly property bool receiver: ["keyboard", "mouse", "hid", "input", "pad"].indexOf(String(modelData.kind)) >= 0
                            width: parent.width
                            icon: receiver ? "bluetooth" : modelData.kind === "storage" ? "files" : "hardware"
                            title: modelData.kind === "storage" ? qsTr("A USB stick is still plugged in")
                                 : receiver ? qsTr("A USB receiver is still plugged in") : qsTr("A USB device is still plugged in")
                            sub: modelData.kind === "storage" ? qsTr("“%1”, a storage stick").arg(modelData.name)
                               : receiver ? qsTr("“%1”, a mouse and keyboard").arg(modelData.name) : qsTr("“%1”").arg(modelData.name)
                            options: [{ label: qsTr("Allow"), value: "allow" }, { label: qsTr("Block"), value: "block" }]
                            current: note.deviceChoice[modelData.name] || "block"
                            onPicked: (v) => { const o = Object.assign({}, note.deviceChoice); o[modelData.name] = v; note.deviceChoice = o }
                        }
                    }
                    Decide {
                        visible: note.files > 0
                        width: parent.width
                        icon: "files"
                        title: qsTr("The shop’s files")
                        sub: note.files === 1 ? qsTr("1 file · %1").arg(LendDesk.sizeText(note.bytes)) : qsTr("%1 files · %2").arg(note.files).arg(LendDesk.sizeText(note.bytes))
                        options: [{ label: qsTr("Keep"), value: "folder" }, { label: qsTr("Throw away"), value: "throw" }]
                        current: note.thingsChoice
                        done: note.decided === "throw" ? qsTr("Thrown away") : note.settled ? qsTr("Kept as a folder") : ""
                        onPicked: (v) => note.thingsChoice = v
                    }
                    Text {
                        visible: (note.rep.addons || []).length === 0 && note.stillIn.length === 0 && note.files === 0
                        text: qsTr("Nothing: the shop left no add-ons, devices or files.")
                        color: Theme.c.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                LendCard {
                    id: shopCard
                    visible: note.checkup.length > 0
                    width: parent.width
                    spacing: 8
                    Item {
                        width: parent.width; height: 26
                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            DoctorIcon { size: 26; anchors.verticalCenter: parent.verticalCenter }
                            Label { anchors.verticalCenter: parent.verticalCenter; text: qsTr("The shop’s check-up") }
                        }
                        Text {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Open in the Doctor’s log")
                            color: LendLook.mono ? LendLook.pen : Theme.c.accent
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                            font.underline: true
                            Accessible.role: Accessible.Link
                            Accessible.name: text
                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -4
                                cursorShape: Qt.PointingHandCursor
                                onClicked: Shell.launchArgs("org.zirah.Doctor", ["--page", "log"])
                            }
                        }
                    }
                    Repeater {
                        model: note.checkup
                        delegate: Item {
                            id: cu
                            required property var modelData
                            width: shopCard.inner.width
                            height: 24
                            Row {
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 9
                                LendStatusIcon { tone: cu.modelData.tone; size: 20 }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: cu.modelData.name
                                    color: Theme.c.text
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                }
                            }
                            Text {
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, parent.width - 180)
                                elide: Text.ElideRight
                                text: cu.modelData.value
                                color: Theme.c.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                            }
                        }
                    }
                }
            }
        }
        Item {
            visible: note.repair
            width: parent.width
            height: Math.max(30, repairFoot.implicitHeight)
            Text {
                id: repairFoot
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 120
                wrapMode: Text.Wrap
                text: qsTr("Your system didn’t change: their drivers live in add-ons you keep or remove, and the rest went with the shop’s space.")
                color: Theme.c.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
            PushButton {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                primary: true
                enabled: !LendDesk.deciding
                text: note.settled ? qsTr("Close") : qsTr("Done")
                onClicked: note.settled ? LendDesk.closeFace() : note.decideAll(note.files > 0 ? note.thingsChoice : "throw")
            }
        }

        // ---- Alex's things ----
        LendCard {
            visible: !note.repair
            width: parent.width
            spacing: 8
            Item {
                width: parent.width
                height: Math.max(34, thingWords.implicitHeight)
                FxIcon { id: thingIcon; size: 30; iconId: "files"; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    id: thingWords
                    x: 44
                    width: parent.width - x - thingButtons.width - 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text {
                        text: qsTr("%1’s things").arg(note.who)
                        color: Theme.c.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        // (things.copied: the folder for the owner was made; things.folder: where)
                        readonly property string folderName: String(note.things.folder || "").split("/").pop()
                        readonly property string then: note.decided === "throw" ? qsTr("Thrown away.") : note.decided === "keep" ? qsTr("Kept for next time.")
                                                     : note.decided !== "folder" ? ""
                                                     : note.things.copied === false ? qsTr("The folder for you couldn’t be made.")
                                                     : folderName !== "" ? qsTr("Kept as a folder for you: “%1”.").arg(folderName) : qsTr("Kept as a folder for you.")
                        text: (note.files === 0 ? qsTr("%1 saved nothing.").arg(note.who)
                            : (note.files === 1 ? qsTr("1 item · %1.").arg(LendDesk.sizeText(note.bytes)) : qsTr("%1 items · %2.").arg(note.files).arg(LendDesk.sizeText(note.bytes))))
                              + (then !== "" && note.files > 0 ? " " + then : "")
                        color: Theme.c.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                Row {
                    id: thingButtons
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    PushButton {
                        visible: note.files > 0 && !note.settled
                        enabled: !LendDesk.deciding
                        icon: note.kind === "partner" ? LendLook.homePath : LendLook.folderPath
                        text: note.kind === "partner" ? qsTr("Keep for next time") : qsTr("Keep as a folder for %1").arg(note.who)
                        onClicked: note.decideAll(note.kind === "partner" ? "keep" : "folder")
                    }
                    PushButton {
                        visible: !note.settled
                        primary: true
                        enabled: !LendDesk.deciding
                        icon: note.files > 0 ? LendLook.trashPath : ""
                        text: note.files > 0 ? qsTr("Throw away") : qsTr("Done")
                        onClicked: note.decideAll("throw")
                    }
                    PushButton {
                        visible: note.settled
                        primary: true
                        text: qsTr("Close")
                        onClicked: LendDesk.closeFace()
                    }
                }
            }
            Text {
                visible: note.files > 0 && !note.settled
                width: parent.width; wrapMode: Text.Wrap
                text: Lend.lastsRestart
                      ? qsTr("Throwing away wipes %1’s space: its key is destroyed, so nothing can be read back, and the swap part is swap again.").arg(note.who)
                      : qsTr("Throwing away wipes %1’s space: its key is destroyed, so nothing can be read back.").arg(note.who)
                color: Theme.c.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }

        // Why it didn't take
        Text {
            visible: Lend.problem !== "" && !LendDesk.deciding
            width: parent.width; wrapMode: Text.Wrap
            text: Lend.problem
            color: LendLook.tone("bad").ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
    }
}
