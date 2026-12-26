import QtQuick
import Zirah.Ui
import Zirah.Pim
import Zirah.Contacts

// Editing a person (or a new one), as on the board "Edit": the picture cut to
// a circle (drag it, zoom it), plain fields with labels you can change, + phone
// / + email / + address / + more, the address book it's kept in (choosing
// another moves it there), and what saving sends where.
Item {
    id: edit
    property var card: ({})          // {} for a new person
    property var books: []
    property string startBook: ""
    property Item menu: null              // the window's ContextMenu
    property Item fileDialog: null        // the window's FileDialog
    property int version: 0
    signal done(string uid)
    signal cancelled()
    signal toast(string text)
    signal command(string id)          // its links and buttons go through Main.qml's run, which comes back to act()
    readonly property var t: Theme.t
    readonly property bool fresh: !card.uid
    readonly property var writable: books.filter(b => !b.readOnly)

    // ---- the form
    property string given: ""
    property string family: ""
    property string org: ""
    property string title: ""
    property string nickname: ""
    property string note: ""
    property string birthdayText: ""
    property bool showNickname: false
    property bool showNote: false
    property bool showBirthday: false
    property string book: ""
    property bool saving: false
    property string problem: ""
    ListModel { id: phones }
    ListModel { id: emails }
    ListModel { id: addresses }
    ListModel { id: urls }

    // ---- the picture: keep, new (cut from `data`) or remove
    property string photoState: "keep"
    property string photoData: ""         // base64 of the whole picture
    property real photoW: 0
    property real photoH: 0
    property real zoom: 1
    property real dx: 0
    property real dy: 0
    readonly property int box: 168
    readonly property bool hasPicture: photoState !== "remove" && photoData !== ""

    function load() {
        const c = card || {}
        let g = c.given || "", f = c.family || ""
        if (!g && !f && c.name && !fresh) {
            const w = c.name.trim().split(/\s+/)
            f = w.length > 1 ? w.pop() : ""
            g = w.join(" ")
        }
        given = g; family = f
        org = c.org || ""; title = c.title || ""; nickname = c.nickname || ""; note = c.note || ""
        birthdayText = c.birthday ? Look.birthdayText(c.birthday) : ""
        showNickname = !!nickname; showNote = !!note; showBirthday = !!birthdayText || fresh
        const fill = (model, list, fallback) => {
            model.clear()
            for (const x of (list || [])) model.append({ label: x.label || fallback, value: x.value || "", pref: x.pref === true })
        }
        fill(phones, c.phones, "mobile"); fill(emails, c.emails, "home"); fill(addresses, c.addresses, "home"); fill(urls, c.urls, "web")
        if (fresh) {
            if (phones.count === 0) phones.append({ label: "mobile", value: "", pref: false })
            if (emails.count === 0) emails.append({ label: "home", value: "", pref: false })
        }
        pickBook()
        photoState = "keep"; photoData = ""; photoW = 0; photoH = 0; zoom = 1; dx = 0; dy = 0
        problem = ""; saving = false
        if (c.hasPhoto && c.uid)
            Pim.ask("photo", { uid: c.uid }, (r) => {
                if (!r.photo || edit.card.uid !== c.uid) return
                const s = Contacts.pictureSize(r.photo)
                if (!s.w) return
                edit.photoData = r.photo; edit.photoW = s.w; edit.photoH = s.h
            })
        Qt.callLater(() => firstField.field.input.forceActiveFocus())
    }
    // Where the card is kept: its own book, the one chosen in the sidebar, or this computer
    function pickBook() {
        const want = (card || {}).book || startBook || (writable.find(b => b.id === "local:contacts") || writable[0] || {}).id || ""
        book = !writable.length || writable.some(b => b.id === want) ? want : writable[0].id
    }
    // The address books may come after the form (a new contact opened at start-up): then
    // nothing was picked, "Kept in" showed no choice and the text read "sends the change to  only"
    onWritableChanged: if (!writable.some(b => b.id === book)) pickBook()
    // Loaded once per editing (a sync that brings the card again doesn't undo typing)
    property string loadedFor: "-"
    onCardChanged: if (loadedFor !== (card.uid || "")) { loadedFor = card.uid || ""; load() }
    Component.onCompleted: if (loadedFor === "-") { loadedFor = card.uid || ""; load() }

    // The editor's commands (Main.qml's list: Edit and Insert)
    function act(id) {
        switch (id) {
        case "save": if (!saving) save(); break
        case "cancelEdit": cancelled(); break
        case "insertPhone": phones.append({ label: phones.count ? "work" : "mobile", value: "", pref: false }); break
        case "insertEmail": emails.append({ label: emails.count ? "work" : "home", value: "", pref: false }); break
        case "insertAddress": addresses.append({ label: "home", value: "", pref: false }); break
        case "insertUrl": urls.append({ label: "web", value: "", pref: false }); break
        case "insertBirthday": showBirthday = true; break
        case "insertNickname": showNickname = true; break
        case "insertNote": showNote = true; break
        case "choosePicture":
            fileDialog.openIn("open", Contacts.lastFolder, "", (path) => edit.choosePicture(path), ["jpg", "jpeg", "png", "webp", "gif", "bmp"])
            break
        case "takePicture": Contacts.takePicture(card.name || ""); break
        case "removePicture": photoState = photoState === "remove" ? "keep" : "remove"; break
        }
    }
    function choosePicture(path) {
        const data = Pim.readPicture(path)
        const s = data ? Contacts.pictureSize(data) : {}
        if (!s.w) { toast(qsTr("That file isn’t a picture Zirah can read.")); return }
        photoData = data; photoW = s.w; photoH = s.h
        zoom = 1; dx = 0; dy = 0
        photoState = "new"
    }
    function clampMove() {
        const cover = box / Math.min(photoW || box, photoH || box)
        const w = (photoW || box) * cover * zoom, h = (photoH || box) * cover * zoom
        dx = Math.max(-(w - box) / 2, Math.min((w - box) / 2, dx))
        dy = Math.max(-(h - box) / 2, Math.min((h - box) / 2, dy))
    }
    function listOf(model) {
        const out = []
        for (let i = 0; i < model.count; ++i) {
            const x = model.get(i)
            if (x.value.trim() !== "") out.push({ label: x.label, value: x.value.trim(), pref: x.pref })
        }
        return out
    }
    function bookWords(id) {
        const b = books.find(x => x.id === id)
        if (!b) return ""
        if (b.group === "local") return qsTr("this computer")
        const w = b.groupWords || ""
        const i = w.lastIndexOf(" · ")
        return i >= 0 ? w.substr(i + 3) : w
    }
    function save() {
        problem = ""
        const bday = Look.parseBirthday(birthdayText)
        if (bday === null) { problem = qsTr("The birthday can’t be read. Try “12 February” or “12 February 1990”."); return }
        const fields = {
            name: "", given: given.trim(), family: family.trim(), org: org.trim(), department: card.department || "",
            title: title.trim(), nickname: nickname.trim(), note: note, birthday: bday,
            prefix: card.prefix || "", middle: card.middle || "", suffix: card.suffix || "",
            emails: listOf(emails), phones: listOf(phones), addresses: listOf(addresses), urls: listOf(urls)
        }
        if (!fields.given && !fields.family && !fields.org && !fields.emails.length && !fields.phones.length) {
            problem = qsTr("Give them a name, a company, an address or a number first.")
            return
        }
        const req = { book: book, fields: fields }
        if (!fresh) req.uid = card.uid
        if (photoState === "remove") req.photo = ""
        else if (photoState === "new" && photoData) req.photo = Contacts.crop(photoData, zoom, dx, dy, box)
        saving = true
        Pim.ask("saveCard", req, (r) => {
            edit.saving = false
            if (r.error) { edit.problem = r.error; return }
            edit.done(r.uid)
        })
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 32
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 18; y: 16
            width: flick.width - 36
            spacing: 12

            Text {
                text: edit.fresh ? qsTr("New contact") : qsTr("Editing %1").arg(edit.card.name || "")
                color: Theme.c.text; font.family: edit.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
            }

            Row {
                width: parent.width
                spacing: 18

                // ---- the picture
                Column {
                    spacing: 8
                    width: edit.box
                    Rectangle {
                        id: frame
                        width: edit.box; height: edit.box
                        radius: Look.ir
                        clip: true
                        color: Look.mono ? Look.paper : Look.heroOf(edit.card.tint || "#0EA5E9").a
                        border.width: 1; border.color: Look.cardBorder
                        Image {
                            id: picture
                            visible: edit.hasPicture
                            readonly property real cover: edit.box / Math.min(edit.photoW || edit.box, edit.photoH || edit.box)
                            width: (edit.photoW || edit.box) * cover * edit.zoom
                            height: (edit.photoH || edit.box) * cover * edit.zoom
                            x: (edit.box - width) / 2 + edit.dx
                            y: (edit.box - height) / 2 + edit.dy
                            // In Mono one bit, in Unix Classic muted, as every picture there
                            readonly property string look: Look.mono ? "mono" : (Look.unix ? "muted" : "")
                            source: !edit.hasPicture ? "" : (look ? "data:image/png;base64," + Contacts.styled(edit.photoData, look)
                                                                  : "data:image/jpeg;base64," + edit.photoData)
                            asynchronous: true
                            smooth: true
                            sourceSize.width: 1024
                        }
                        Face {
                            visible: !edit.hasPicture
                            anchors.centerIn: parent
                            size: 120
                            initials: ((edit.given || "").charAt(0) + (edit.family || "").charAt(0)).toUpperCase() || "?"
                            tint: edit.card.tint || "#64748B"
                        }
                        // Outside the circle, dimmed; the circle dashed
                        Canvas {
                            anchors.fill: parent
                            visible: edit.hasPicture
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.reset()
                                const r = width / 2 - 4
                                ctx.fillStyle = Look.mono ? "rgba(255,255,255,0.6)" : "rgba(0,0,0,0.42)"
                                ctx.beginPath()
                                ctx.rect(0, 0, width, height)
                                ctx.arc(width / 2, height / 2, r, 0, Math.PI * 2, true)
                                ctx.fill()
                                ctx.strokeStyle = Look.mono ? "#000000" : "#FFFFFF"
                                ctx.lineWidth = 2
                                ctx.setLineDash([6, 4])
                                ctx.beginPath()
                                ctx.arc(width / 2, height / 2, r, 0, Math.PI * 2)
                                ctx.stroke()
                            }
                        }
                        MouseArea {
                            id: moveMouse
                            anchors.fill: parent
                            enabled: edit.hasPicture
                            hoverEnabled: true
                            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            property real lx: 0
                            property real ly: 0
                            onPressed: (m) => { lx = m.x; ly = m.y }
                            onPositionChanged: (m) => {
                                edit.dx += m.x - lx; edit.dy += m.y - ly
                                lx = m.x; ly = m.y
                                edit.clampMove()
                                edit.photoState = "new"
                            }
                            onWheel: (w) => {
                                edit.zoom = Math.max(1, Math.min(4, edit.zoom * (w.angleDelta.y > 0 ? 1.08 : 1 / 1.08)))
                                edit.clampMove()
                                edit.photoState = "new"
                            }
                        }
                        Accessible.role: Accessible.Graphic
                        Accessible.name: edit.hasPicture ? qsTr("Picture: drag to move it in the circle") : qsTr("No picture")
                        HoverTip { target: frame; hovered: moveMouse.enabled && moveMouse.containsMouse && !moveMouse.pressed; text: qsTr("Picture: drag to move it in the circle") }
                    }
                    Row {
                        width: edit.box
                        spacing: 6
                        opacity: edit.hasPicture ? 1 : 0.4
                        PathIcon { size: 12; lineWidth: 2.4; path: "M5 12h14"; color: Theme.c.muted; anchors.verticalCenter: parent.verticalCenter }
                        ValueSlider {
                            id: zoomSlider
                            width: edit.box - 36
                            anchors.verticalCenter: parent.verticalCenter
                            from: 1; to: 4; step: 0.05
                            value: edit.zoom
                            enabled: edit.hasPicture
                            name: qsTr("Zoom")
                            onMoved: (v) => { edit.zoom = v; edit.clampMove(); edit.photoState = "new" }
                            HoverHandler { id: zoomHover }
                            HoverTip { target: zoomSlider; hovered: zoomHover.hovered && zoomSlider.enabled; text: qsTr("Zoom") }
                        }
                        PathIcon { size: 12; lineWidth: 2.4; path: Look.icons.plus; color: Theme.c.muted; anchors.verticalCenter: parent.verticalCenter }
                    }
                    IconBtn {
                        width: edit.box
                        icon: "photo"; text: qsTr("Choose a picture…")
                        command: "choosePicture"
                        onClicked: edit.command(command)
                    }
                    // Zirah Camera's one-picture sheet: Contacts gets only the picture kept
                    IconBtn {
                        width: edit.box
                        icon: "photo"; text: qsTr("Take one…")
                        command: "takePicture"
                        onClicked: edit.command(command)
                    }
                    Connections {
                        target: Contacts
                        function onPictureTaken(path) { edit.choosePicture(path); Contacts.forgetTaken(path) }
                        function onTakeFailed(why) { toast(why) }
                    }
                    Text {
                        visible: edit.hasPicture
                        width: edit.box
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Remove picture")
                        color: Look.tone("bad").ink; font.family: edit.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: edit.command("removePicture") }
                        Accessible.role: Accessible.Button
                        Accessible.name: text
                    }
                    Text {
                        visible: edit.photoState === "remove" && edit.photoData !== ""
                        width: edit.box
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Put it back")
                        color: Look.accent; font.family: edit.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: edit.command("removePicture") }
                    }
                }

                // ---- the fields
                Column {
                    id: fieldsCol
                    width: parent.width - edit.box - 18
                    spacing: 8

                    FieldRow { id: firstField; width: fieldsCol.width; label: qsTr("first", "name"); text: edit.given; onEdited: (v) => edit.given = v }
                    FieldRow { width: fieldsCol.width; label: qsTr("last", "name"); text: edit.family; onEdited: (v) => edit.family = v }
                    FieldRow { width: fieldsCol.width; label: qsTr("company"); text: edit.org; onEdited: (v) => edit.org = v }
                    FieldRow { width: fieldsCol.width; label: qsTr("job"); text: edit.title; onEdited: (v) => edit.title = v }
                    FieldRow { width: fieldsCol.width; visible: edit.showNickname; label: qsTr("nickname"); text: edit.nickname; onEdited: (v) => edit.nickname = v }

                    // Phones, addresses, web pages: each with its own label
                    Repeater {
                        model: [{ m: phones, opts: ["mobile", "work", "home", "other"], ph: "+44 7700 900000" },
                                { m: emails, opts: ["home", "work", "other"], ph: "name@example.com" },
                                { m: addresses, opts: ["home", "work", "other"], ph: qsTr("Street, town") },
                                { m: urls, opts: ["web", "work", "home"], ph: "example.com" }]
                        delegate: Column {
                            id: group
                            required property var modelData
                            width: fieldsCol.width
                            spacing: 8
                            Repeater {
                                model: group.modelData.m
                                delegate: Row {
                                    id: mr
                                    required property int index
                                    required property string label
                                    required property string value
                                    width: fieldsCol.width
                                    spacing: 8
                                    LabelBox {
                                        id: rowLabel
                                        label: mr.label
                                        options: group.modelData.opts
                                        onMenuAsked: edit.openLabels(rowLabel, group.modelData.opts, (v) => group.modelData.m.setProperty(mr.index, "label", v))
                                    }
                                    Field {
                                        width: mr.width - 90 - 30
                                        text: mr.value
                                        placeholder: group.modelData.ph
                                        name: mr.label
                                        onEdited: group.modelData.m.setProperty(mr.index, "value", text)
                                    }
                                    Item {
                                        id: removeRow
                                        width: 22; height: 30
                                        PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.4; path: Look.icons.x; color: xm.containsMouse ? Look.tone("bad").ink : Theme.c.muted }
                                        MouseArea { id: xm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: group.modelData.m.remove(mr.index) }
                                        Accessible.role: Accessible.Button
                                        Accessible.name: qsTr("Remove %1").arg(mr.label)
                                        HoverTip { target: removeRow; hovered: xm.containsMouse; text: qsTr("Remove") }
                                    }
                                }
                            }
                        }
                    }
                    FieldRow {
                        id: bdayRow
                        width: fieldsCol.width
                        visible: edit.showBirthday
                        label: qsTr("birthday")
                        placeholder: qsTr("12 February, or 12 February 1990")
                        text: edit.birthdayText
                        field.warn: Look.parseBirthday(edit.birthdayText) === null
                        onEdited: (v) => edit.birthdayText = v
                    }
                    Text {
                        // How it was read, when that isn't plain from what was typed
                        readonly property string read: {
                            const b = Look.parseBirthday(edit.birthdayText)
                            return b ? Look.birthdayText(b) + (Look.birthdayHasYear(b) ? "" : qsTr(" · year not set")) : ""
                        }
                        visible: edit.showBirthday && read !== "" && read !== edit.birthdayText.trim()
                        x: 90
                        text: read
                        color: Theme.c.muted; font.family: edit.t.font; font.pixelSize: Theme.fs(11)
                    }
                    Row {
                        visible: edit.showNote
                        width: fieldsCol.width
                        spacing: 8
                        Rectangle {
                            width: 82; height: 30; radius: Theme.c.fieldRadius
                            border.width: Look.mono ? 1 : 0; border.color: Theme.c.fieldBorder
                            color: Look.mono ? Look.paper : (Look.dark ? Qt.rgba(1, 1, 1, 0.04) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.035))
                            Text { x: 8; anchors.verticalCenter: parent.verticalCenter; text: qsTr("notes"); color: Theme.c.muted; font.family: edit.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        Rectangle {
                            width: fieldsCol.width - 90
                            height: Math.max(30, noteInput.contentHeight + 14)
                            radius: Theme.c.fieldRadius
                            color: Theme.c.fieldBg
                            border.width: noteInput.activeFocus && !Theme.c.square ? 2 : 1
                            border.color: noteInput.activeFocus ? Theme.c.accent : Theme.c.fieldBorder
                            TextEdit {
                                id: noteInput
                                x: 8; y: 7; width: parent.width - 16
                                text: edit.note
                                wrapMode: TextEdit.Wrap
                                color: Theme.c.fieldText
                                selectionColor: Theme.c.accent; selectedTextColor: "#FFFFFF"
                                selectByMouse: true
                                font.family: edit.t.font; font.pixelSize: Theme.fs(13)
                                onTextChanged: if (activeFocus) edit.note = text
                                Accessible.name: qsTr("Notes")
                                SpellCheck { field: "contacts/notes"; place: qsTr("Contacts’ notes"); app: "Contacts" }
                            }
                        }
                    }
                    Row {
                        x: 90
                        spacing: 16
                        Repeater {
                            model: [{ k: "phone", l: qsTr("+ phone") }, { k: "email", l: qsTr("+ email") }, { k: "address", l: qsTr("+ address") }, { k: "more", l: qsTr("+ more…") }]
                            delegate: Text {
                                id: addLink
                                required property var modelData
                                text: modelData.l
                                color: Look.accent; font.family: edit.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                MouseArea {
                                    anchors.fill: parent; anchors.margins: -3
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        const k = addLink.modelData.k
                                        if (k === "phone") edit.command("insertPhone")
                                        else if (k === "email") edit.command("insertEmail")
                                        else if (k === "address") edit.command("insertAddress")
                                        else {
                                            const p = addLink.mapToItem(edit.menu, 0, addLink.height + 4)
                                            edit.menu.menuWidth = 180
                                            const items = []
                                            if (!edit.showBirthday) items.push({ id: "more:birthday", label: qsTr("Birthday") })
                                            if (!edit.showNickname) items.push({ id: "more:nickname", label: qsTr("Nickname") })
                                            items.push({ id: "more:url", label: qsTr("Web page") })
                                            if (!edit.showNote) items.push({ id: "more:note", label: qsTr("Notes") })
                                            edit.menu.openAt(p.x, p.y, items, false)
                                        }
                                    }
                                }
                                Accessible.role: Accessible.Button
                                Accessible.name: text
                            }
                        }
                    }
                }
            }

            // ---- where it's kept
            Rectangle {
                width: parent.width
                height: keptFlow.implicitHeight + 20
                radius: Look.ir
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                Flow {
                    id: keptFlow
                    x: 12; y: 10
                    width: parent.width - 24
                    spacing: 10
                    Text { height: 28; verticalAlignment: Text.AlignVCenter; text: qsTr("Kept in"); color: Theme.c.muted; font.family: edit.t.font; font.pixelSize: Theme.fs(12) }
                    Repeater {
                        model: edit.writable
                        delegate: Rectangle {
                            id: home
                            required property var modelData
                            readonly property bool on: modelData.id === edit.book
                            height: 28
                            width: homeRow.implicitWidth + 20
                            radius: Look.ir
                            color: on ? Look.accentSoft : (hm.containsMouse ? Theme.c.hover : "transparent")
                            border.width: 1; border.color: on ? Look.accent : Look.cardBorder
                            Row {
                                id: homeRow
                                anchors.centerIn: parent
                                spacing: 7
                                Rectangle {
                                    width: 14; height: 14; radius: 7
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: home.on ? Look.accentFill : (Look.mono ? Look.paper : Theme.c.fieldBg)
                                    border.width: home.on ? 0 : 1.5; border.color: Look.cardBorder
                                    Rectangle { visible: home.on; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: Look.mono ? Look.paper : "#FFFFFF" }
                                }
                                Text {
                                    text: home.modelData.name + " · " + edit.bookWords(home.modelData.id)
                                    color: Theme.c.text; font.family: edit.t.font; font.pixelSize: Theme.fs(11.5); font.weight: home.on ? Font.DemiBold : Font.Normal
                                }
                            }
                            MouseArea { id: hm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: edit.book = home.modelData.id }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: home.modelData.name
                            Accessible.checked: home.on
                        }
                    }
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                lineHeight: 1.15
                text: {
                    const where = edit.bookWords(edit.book)
                    const moved = !edit.fresh && edit.card.book && edit.card.book !== edit.book
                    const first = moved ? qsTr("Saving moves %1 to %2: the card leaves %3.").arg(edit.card.name || qsTr("them")).arg(where).arg(edit.bookWords(edit.card.book))
                                        : (where === qsTr("this computer") ? qsTr("Kept on this computer only (and in Backup); nothing is sent anywhere.")
                                                                           : qsTr("Saving sends the change to %1 only.").arg(where))
                    return first + " " + qsTr("Fields Zirah doesn’t show (a phonetic name, a custom field from another app) are kept as they were.")
                }
                color: Theme.c.muted; font.family: edit.t.font; font.pixelSize: Theme.fs(11)
            }
            Item {
                width: parent.width; height: 30
                Text {
                    anchors.left: parent.left; anchors.right: buttons.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    wrapMode: Text.Wrap
                    text: edit.problem
                    color: Look.tone("bad").ink; font.family: edit.t.font; font.pixelSize: Theme.fs(12)
                }
                Row {
                    id: buttons
                    anchors.right: parent.right
                    spacing: 8
                    IconBtn { text: qsTr("Cancel"); command: "cancelEdit"; keyTip: true; onClicked: edit.command(command) }
                    IconBtn { text: edit.saving ? qsTr("Saving…") : qsTr("Save"); command: "save"; keyTip: true; primary: true; enabled: !edit.saving; onClicked: edit.command(command) }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 2 }

    // The labels' menu and "+ more…"
    property var labelDone: null
    function openLabels(box, options, done) {
        const p = box.mapToItem(edit.menu, 0, box.height + 2)
        edit.menu.menuWidth = 150
        labelDone = done
        edit.menu.openAt(p.x, p.y, options.map(o => ({ id: "label:" + o, label: o, checked: o === box.label })), false)
    }
    Connections {
        target: edit.menu
        function onChosen(id) {
            if (id.startsWith("label:") && edit.labelDone) { edit.labelDone(id.slice(6)); edit.labelDone = null }
            else if (id === "more:birthday") edit.command("insertBirthday")
            else if (id === "more:nickname") edit.command("insertNickname")
            else if (id === "more:note") edit.command("insertNote")
            else if (id === "more:url") edit.command("insertUrl")
        }
    }
    Shortcut { sequence: "Ctrl+S"; enabled: edit.visible; onActivated: edit.command("save") }
    Keys.onEscapePressed: edit.command("cancelEdit")
}
