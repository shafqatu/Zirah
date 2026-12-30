import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Certificates: yours (with a private key, to sign and to read
// mail encrypted to you), other people's, and the authorities this account
// trusts; plus making a certificate or a request for your organization.
// At the top, your certificate drawn as an identity card (name, address, what
// it's for, who vouches for it and how much of its life is left), with how
// many of each kind this account keeps.
// The store is shared with Mail and Zirah Reader (see certificates.h).
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#4338CA"
    readonly property var hue: Paint.hue(hueColor, t, c)
    // The identity card: the one picked under Yours, else the first
    readonly property var yoursRows: Certificates.revision >= 0 ? Certificates.list("yours") : []
    readonly property var peopleRows: Certificates.revision >= 0 ? Certificates.list("people") : []
    readonly property var authorityRows: Certificates.revision >= 0 ? Certificates.list("authorities") : []
    readonly property var cardRow: {
        const s = selected.yours
        return yoursRows.find(r => r.id === s) || yoursRows[0] || null
    }
    readonly property var card: cardRow && Certificates.revision >= 0 ? Certificates.details("yours", cardRow.id) : ({})
    function initials(name) {
        const w = (name || "").trim().split(/\s+/).filter(x => x)
        return w.length === 0 ? "?" : (w[0].charAt(0) + (w.length > 1 ? w[w.length - 1].charAt(0) : "")).toUpperCase()
    }
    // Like the menus: classic themes and Gel highlight in the selection colour
    readonly property bool solidSel: ["unix", "gray", "mono", "gel"].indexOf(t.style) >= 0
    // The tokens are strings; Qt.darker(x, 1) turns one into a colour with .r .g .b
    function tint(col, a) { const k = Qt.darker(col, 1); return Qt.rgba(k.r, k.g, k.b, a) }
    readonly property color selFill: solidSel ? c.selBg : tint(c.accent, 0.12)
    readonly property color selInk: solidSel ? c.selText : c.text

    property string tab: "yours"                 // yours, people, authorities, create
    onHostChanged: if (host && ["yours", "people", "authorities", "create"].indexOf(host.subPage) >= 0) tab = host.subPage
    readonly property string listKind: tab === "create" ? "yours" : tab
    property var selected: ({ yours: "", people: "", authorities: "" })
    readonly property var rows: Certificates.revision >= 0 ? Certificates.list(listKind) : []
    readonly property string currentId: {
        const s = selected[listKind]
        if (s && rows.some(r => r.id === s)) return s
        return rows.length ? rows[0].id : ""
    }
    readonly property var detail: currentId !== "" && Certificates.revision >= 0 ? Certificates.details(listKind, currentId) : ({})
    function select(kind, id) {
        const s = Object.assign({}, selected)
        s[kind] = id
        selected = s
    }

    function kindColor(k) { return k === "ok" ? c.ok : (k === "warn" ? c.warn : (k === "bad" ? c.bad : c.muted)) }
    function fileName(path) { return path.slice(path.lastIndexOf("/") + 1) }
    function saved(r) {
        if (r.error) host.toast(r.error)
        else host.toast(qsTr("Saved to Documents as %1.").arg(r.name))
    }

    // ---- actions on the selected certificate ----------------------------------------
    function act(action) {
        const kind = listKind, id = currentId, name = detail.name
        if (action === "export") {
            if (kind === "yours") { exportFormat = "crt"; exporting = true; return }
            saved(Certificates.exportItem(kind, id, "crt", ""))
        } else if (action === "csr") {
            saved(Certificates.exportItem("yours", id, "csr", ""))
        } else if (action === "import") {
            chooseImport()
        } else if (action === "renew") {
            const r = Certificates.renew(id)
            if (r.error) host.toast(r.error)
            else if (r.request) host.toast(qsTr("Renewal request saved to Documents as %1. Send it to your IT team, then import what they send back.").arg(fileName(r.request)))
            else host.toast(qsTr("Renewed: “%1” is valid for two more years.").arg(name))
        } else if (action === "trust") {
            const why = Certificates.setTrusted(id, true)
            host.toast(why || qsTr("%1 is trusted again.").arg(name))
        } else if (action === "distrust") {
            host.confirm.ask(qsTr("Distrust %1?").arg(name),
                             qsTr("Mail and Zirah Reader will refuse certificates and signatures it vouches for. You can trust it again here at any time."),
                             qsTr("Distrust"), () => { const why = Certificates.setTrusted(id, false); if (why) host.toast(why) })
        } else if (action === "remove") {
            if (kind === "yours")
                host.confirm.ask(qsTr("Remove “%1”?").arg(name),
                                 qsTr("It goes to the Trash with its private key, so you can still put it back. Once the Trash is emptied, mail encrypted to this certificate can’t be read here. Export it first to keep a copy."),
                                 qsTr("Move to Trash"), () => { const why = Certificates.remove(kind, id); if (why) host.toast(why) })
            else if (kind === "people")
                host.confirm.ask(qsTr("Remove %1’s certificate?").arg(name),
                                 qsTr("Mail can’t encrypt to them until they send you signed mail again, or you import it again."),
                                 qsTr("Remove"), () => { const why = Certificates.remove(kind, id); if (why) host.toast(why) })
            else
                host.confirm.ask(qsTr("Stop trusting %1?").arg(name),
                                 qsTr("Mail and Zirah Reader will no longer trust what it vouches for."),
                                 qsTr("Remove"), () => { const why = Certificates.remove(kind, id); if (why) host.toast(why) })
        }
    }

    // ---- importing -----------------------------------------------------------------------
    property string importPath: ""
    property var importInfo: ({})
    function chooseImport() {
        const files = Certificates.findFiles()
        if (!files.length) {
            host.toast(qsTr("No certificate files in Downloads, Documents or on the Desktop. Save the file there, then choose Import… again."))
            return
        }
        host.picker.open(qsTr("Choose a certificate file"), files.map(f => ({ value: f.path, label: f.name, sub: f.folder })), "",
                         (path) => page.startImport(path))
    }
    function startImport(path) {
        exporting = false
        importPassword.text = ""
        importPath = path
        importInfo = Certificates.inspect(path, "")
        if (importInfo.what === "password") importPassword.input.forceActiveFocus()
    }
    function finishImport() {
        if (importInfo.what === "password") {
            importInfo = Certificates.inspect(importPath, importPassword.text)
            return
        }
        const why = Certificates.importFile(importPath, importPassword.text, importInfo.what === "authority")
        if (why) { host.toast(why); return }
        const where = { identity: "yours", answer: "yours", person: "people", authority: "authorities" }[importInfo.what]
        host.toast({ identity: qsTr("Added to your certificates."), answer: qsTr("Your organization’s certificate joined its key. It’s ready to use."),
                     person: qsTr("Added %1’s certificate.").arg(importInfo.name), authority: qsTr("%1 is trusted now.").arg(importInfo.name) }[importInfo.what])
        importPath = ""
        importPassword.text = ""
        tab = where
    }

    // ---- exporting yours -------------------------------------------------------------------
    property bool exporting: false
    property string exportFormat: "crt"
    function finishExport() {
        if (exportFormat === "p12" && exportPassword.text !== exportPassword2.text) { host.toast(qsTr("The two passwords aren’t the same.")); return }
        const r = Certificates.exportItem("yours", currentId, exportFormat, exportPassword.text)
        saved(r)
        if (!r.error) { exporting = false; exportPassword.text = ""; exportPassword2.text = "" }
    }

    // ---- creating ----------------------------------------------------------------------------
    property string createPurpose: "email"
    property string createVouch: "org"
    property string createKey: "ec"
    function doCreate() {
        const r = Certificates.create({ purpose: createPurpose, vouch: createVouch, key: createKey, name: nameField.text, email: emailField.text })
        if (r.error && !r.id) { host.toast(r.error); return }
        select("yours", r.id)
        tab = "yours"
        nameField.text = ""; emailField.text = ""
        if (r.error) host.toast(r.error)
        else if (r.request) host.toast(qsTr("Request saved to Documents as %1. Send it to your IT team, then import the certificate they send back.").arg(fileName(r.request)))
        else host.toast(qsTr("Certificate made. Mail and Zirah Reader can use it now."))
    }

    // ---- pieces ---------------------------------------------------------------------------------
    component CertGlyph: Rectangle {
        property color tint: "#2563EB"
        width: 34; height: 34
        radius: page.c.itemRadius
        color: page.c.mono ? "#FFFFFF" : tint
        border.width: page.c.mono ? 1 : 0; border.color: "#000000"
        PathIcon {
            anchors.centerIn: parent
            size: 18; lineWidth: 2
            path: "M4 4h16v11H4z M8 8h8 M8 11h5 M15 15l-1.5 6 2.5-1.5 2.5 1.5-1.5-6"
            color: page.c.mono ? "#000000" : "#FFFFFF"
        }
    }

    component CertRow: Item {
        id: cr
        property var row: ({})
        property bool on: false
        property bool showGroup: false
        signal picked()
        width: ListView.view ? ListView.view.width : (parent ? parent.width : 0)
        height: body.y + body.height
        Text {
            id: groupText
            visible: cr.showGroup
            width: parent.width
            leftPadding: 16; topPadding: 12; bottomPadding: 6
            text: (cr.row.group || "").toUpperCase()
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
        }
        Rectangle {
            id: body
            y: cr.showGroup ? groupText.height : 0
            width: parent.width; height: 64
            color: cr.on ? page.selFill : (rowMouse.containsMouse ? page.c.hover : "transparent")
            Rectangle { width: parent.width; height: 1; color: page.c.divider }
            CertGlyph { x: 14; anchors.verticalCenter: parent.verticalCenter; tint: cr.row.color || "#2563EB" }
            Column {
                x: 60; width: parent.width - x - 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text { width: parent.width; elide: Text.ElideRight; text: cr.row.name || ""; color: cr.on ? page.selInk : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { width: parent.width; elide: Text.ElideRight; text: cr.row.sub || ""; color: cr.on && page.solidSel ? page.selInk : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                Row {
                    width: parent.width
                    spacing: 6
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: page.c.square ? 0 : 3.5; color: cr.on && page.solidSel ? page.selInk : page.kindColor(cr.row.kind) }
                    Text { width: parent.width - 13; elide: Text.ElideRight; text: cr.row.state || ""; color: cr.on ? page.selInk : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; onClicked: cr.picked() }
            Accessible.role: Accessible.ListItem
            Accessible.name: (cr.row.name || "") + ", " + (cr.row.state || "")
        }
    }

    component OptionCard: Rectangle {
        id: oc
        property string title: ""
        property string note: ""
        property bool on: false
        signal picked()
        width: parent ? parent.width : 0
        height: ocText.implicitHeight + 20
        radius: page.c.itemRadius
        color: on && !page.c.mono ? page.tint(page.c.accent, 0.06) : "transparent"
        border.width: on ? 2 : 1
        border.color: on ? page.c.accent : page.c.divider
        Rectangle {
            x: 12; y: 12
            width: 16; height: 16; radius: page.c.square ? 0 : 8
            color: "transparent"
            border.width: oc.on ? 5 : 1
            border.color: oc.on ? page.c.accent : page.c.muted
        }
        Column {
            id: ocText
            x: 38; y: 10; width: parent.width - x - 12
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: oc.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: oc.note; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        }
        MouseArea { anchors.fill: parent; onClicked: oc.picked() }
        Accessible.role: Accessible.RadioButton
        Accessible.name: oc.title
        Accessible.checked: oc.on
    }

    // ---- Your identity card -----------------------------------------------------------
    component Glyph: Shape {
        property string d
        property color ink
        property real px: 18
        property real stroke: 2
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: stroke; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }
    PageHero {
        id: hero
        width: parent.width
        hue: page.hueColor
        padding: 18
        // Side by side, or the picture above the words when the window is narrow
        Grid {
            id: heroRow
            width: parent.width
            columns: width >= 600 ? 2 : 1
            verticalItemAlignment: Grid.AlignVCenter
            spacing: 22
            // The card itself
            Item {
                id: idSlot
                width: 360; height: 214
                // A certificate of yours
                Rectangle {
                    id: idCard
                    visible: page.cardRow !== null
                    readonly property color base: page.cardRow ? page.cardRow.color : page.hueColor
                    readonly property color ink: page.c.mono ? page.c.text : "#FFFFFF"
                    readonly property color inkSoft: page.c.mono ? page.c.text : Paint.alpha("#FFFFFF", 0.78)
                    anchors.fill: parent
                    radius: page.c.square ? 0 : 16
                    border.width: page.c.mono ? 2 : 0; border.color: page.c.text
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: page.c.mono ? page.c.bg : Paint.mix(idCard.base, "#0F172A", page.t.style === "gray" || page.t.style === "unix" ? 0.3 : 0.08) }
                        GradientStop { position: 1; color: page.c.mono ? page.c.bg : Paint.mix(idCard.base, "#0F172A", 0.5) }
                    }
                    clip: true
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("Your certificate: %1, %2").arg(page.card.name || "").arg(page.card.validity || "")
                    // Guilloché rings, for depth
                    Repeater {
                        model: page.c.mono ? [] : [[250, -80, 230], [290, -40, 170], [-60, 130, 200]]
                        delegate: Rectangle {
                            required property var modelData
                            x: modelData[0]; y: modelData[1]; width: modelData[2]; height: width; radius: width / 2
                            color: "transparent"; border.width: 1; border.color: Paint.alpha("#FFFFFF", 0.13)
                        }
                    }
                    // What it's for
                    Text {
                        x: 20; y: 16
                        text: (page.cardRow ? page.cardRow.sub.split(" · ")[0] : "").toUpperCase()
                        color: idCard.inkSoft; font.family: page.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold; font.letterSpacing: 0.9
                    }
                    // The chip
                    Rectangle {
                        x: 20; y: 44
                        width: 40; height: 30; radius: page.c.square ? 0 : 5
                        color: page.c.mono ? page.c.bg : "#FCD34D"
                        border.width: 1; border.color: page.c.mono ? page.c.text : "#B45309"
                        Shape {
                            anchors.fill: parent
                            preferredRendererType: Shape.CurveRenderer
                            ShapePath { strokeColor: page.c.mono ? page.c.text : "#B45309"; strokeWidth: 1; fillColor: "transparent"
                                        PathSvg { path: "M0 10 H13 M0 20 H13 M27 10 H40 M27 20 H40 M13 0 V30 M27 0 V30 M13 15 H27" } }
                        }
                    }
                    // Whose
                    Rectangle {
                        anchors.right: parent.right; anchors.rightMargin: 20; y: 16
                        width: 54; height: 54; radius: page.c.square ? 0 : 27
                        color: page.c.mono ? page.c.bg : Paint.alpha("#FFFFFF", 0.18)
                        border.width: 2; border.color: page.c.mono ? page.c.text : Paint.alpha("#FFFFFF", 0.5)
                        Text { anchors.centerIn: parent; text: page.initials(page.card.name); color: idCard.ink; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                    }
                    Column {
                        x: 20; y: 88
                        width: parent.width - 40
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideRight; text: page.card.name || ""; color: idCard.ink; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: page.card.email || page.card.line || ""; color: idCard.inkSoft; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    // Its life: used so far, and until when
                    Column {
                        x: 20; y: 146
                        width: parent.width - 40 - seal.width - 12
                        spacing: 5
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: page.card.until ? qsTr("Valid until %1").arg(page.card.until) : (page.card.validity || "")
                            color: idCard.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                        }
                        Rectangle {
                            width: parent.width; height: 5; radius: page.c.square ? 0 : 2.5
                            color: page.c.mono ? page.c.bg : Paint.alpha("#FFFFFF", 0.22)
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            Rectangle {
                                width: parent.width * Math.max(0.02, page.card.used || 0); height: parent.height; radius: parent.radius
                                color: page.c.mono ? page.c.text : page.card.kind === "bad" ? "#FCA5A5" : page.card.kind === "warn" ? "#FCD34D" : "#FFFFFF"
                            }
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: page.card.self === true ? qsTr("Made on this computer") : page.card.issuer ? qsTr("Vouched for by %1").arg(page.card.issuer) : (page.card.line || "")
                            color: idCard.inkSoft; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                    }
                    // The seal: its state
                    Item {
                        id: seal
                        anchors.right: parent.right; anchors.rightMargin: 18; anchors.bottom: parent.bottom; anchors.bottomMargin: 16
                        width: 46; height: 46
                        Shape {
                            anchors.fill: parent
                            preferredRendererType: Shape.CurveRenderer
                            ShapePath {
                                scale: Qt.size(46 / 24, 46 / 24)
                                fillColor: page.c.mono ? page.c.bg : page.card.kind === "ok" ? "#FFFFFF" : page.card.kind === "bad" ? "#FCA5A5" : "#FCD34D"
                                strokeColor: page.c.mono ? page.c.text : "transparent"; strokeWidth: 1
                                PathSvg { path: "M12 2l2.2 1.6 2.7-.2.9 2.6 2.3 1.5-.8 2.6.8 2.6-2.3 1.5-.9 2.6-2.7-.2L12 18l-2.2-1.6-2.7.2-.9-2.6-2.3-1.5.8-2.6-.8-2.6 2.3-1.5.9-2.6 2.7.2z" }
                            }
                            ShapePath {
                                scale: Qt.size(46 / 24, 46 / 24)
                                fillColor: "transparent"; strokeColor: page.c.mono ? page.c.text : Paint.mix(idCard.base, "#0F172A", 0.35); strokeWidth: 1.8
                                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                                PathSvg { path: page.card.kind === "ok" ? "M8.5 10l2.4 2.4 4.6-4.6" : "M12 6.5v4 M12 13h.01" }
                            }
                            ShapePath {
                                scale: Qt.size(46 / 24, 46 / 24)
                                fillColor: page.c.mono ? page.c.bg : page.card.kind === "ok" ? "#FFFFFF" : "#FCD34D"
                                strokeColor: page.c.mono ? page.c.text : "transparent"; strokeWidth: 1
                                PathSvg { path: "M8 16.5L6.5 22l2.8-1.4L11 23l1-5z M16 16.5l1.5 5.5-2.8-1.4L13 23l-1-5z" }
                            }
                        }
                    }
                }
                // None yet: an empty card to fill
                Rectangle {
                    visible: page.cardRow === null
                    anchors.fill: parent
                    radius: page.c.square ? 0 : 16
                    color: page.c.mono ? page.c.bg : page.c.card
                    border.width: 2; border.color: page.c.mono ? page.c.text : page.hue.line
                    Shape {
                        preferredRendererType: Shape.CurveRenderer
                        anchors.fill: parent
                        visible: !page.c.mono
                        ShapePath {
                            strokeColor: page.hue.mid; strokeWidth: 1.5; fillColor: "transparent"; strokeStyle: ShapePath.DashLine; dashPattern: [4, 3]
                            PathSvg { path: "M12 6 H348 Q354 6 354 12 V202 Q354 208 348 208 H12 Q6 208 6 202 V12 Q6 6 12 6 Z" }
                        }
                    }
                    Column {
                        anchors.centerIn: parent
                        width: parent.width - 60
                        spacing: 8
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 46; height: 46; radius: page.c.square ? 0 : 23
                            color: page.c.mono ? page.c.bg : page.hue.soft
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            Glyph { anchors.centerIn: parent; px: 22; d: "M4 4h16v11H4z M8 8h8 M8 11h5 M15 15l-1.5 6 2.5-1.5 2.5 1.5-1.5-6"; ink: page.hue.ink }
                        }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("No certificate of yours yet"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: qsTr("Make one to sign and encrypt mail, or import the .p12 file your organization gave you."); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
            // What this account keeps
            Column {
                width: heroRow.columns === 2 ? parent.width - idSlot.width - heroRow.spacing : parent.width
                spacing: 10
                Text { text: qsTr("THIS ACCOUNT KEEPS"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                Repeater {
                    model: [{ tab: "yours", n: page.yoursRows.length, label: qsTr("of yours"), sub: qsTr("With a private key, to sign and decrypt") },
                            { tab: "people", n: page.peopleRows.length, label: qsTr("of other people"), sub: qsTr("To encrypt to them, check what they sign") },
                            { tab: "authorities", n: page.authorityRows.filter(r => r.kind === "ok").length, label: qsTr("authorities trusted"), sub: qsTr("Who may vouch for others") }]
                    delegate: Rectangle {
                        id: keep
                        required property var modelData
                        readonly property bool on: page.tab === modelData.tab
                        width: parent.width; height: 50
                        radius: page.c.itemRadius
                        color: page.c.mono ? page.c.bg : page.c.card
                        border.width: on ? 2 : 1
                        border.color: on ? (page.c.mono ? page.c.text : page.c.accent) : keepMouse.containsMouse ? page.hue.mid : (page.c.mono ? page.c.text : page.hue.line)
                        Text {
                            id: keepN
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            width: 44; horizontalAlignment: Text.AlignHCenter
                            text: String(keep.modelData.n)
                            color: page.c.mono ? page.c.text : page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold
                        }
                        Column {
                            x: keepN.x + keepN.width + 8; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - 12
                            Text { width: parent.width; elide: Text.ElideRight; text: keep.modelData.label; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; elide: Text.ElideRight; text: keep.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                        MouseArea { id: keepMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.tab = keep.modelData.tab }
                        Accessible.role: Accessible.Button
                        Accessible.name: keep.modelData.n + " " + keep.modelData.label
                    }
                }
                Row {
                    width: parent.width
                    spacing: 6
                    Glyph { id: keysGlyph; px: 13; y: 1; d: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"; ink: page.c.mono ? page.c.text : page.c.ok }
                    Text { width: parent.width - keysGlyph.width - 6; wrapMode: Text.Wrap; text: qsTr("Private keys never leave this computer unless you export them"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                }
            }
        }
    }

    // ---- the top row ------------------------------------------------------------------------
    Item {
        width: parent.width
        height: tabs.height
        Segmented {
            id: tabs
            options: [{ label: qsTr("Yours"), value: "yours" }, { label: qsTr("People"), value: "people" },
                      { label: qsTr("Authorities"), value: "authorities" }, { label: qsTr("Create"), value: "create" }]
            current: page.tab
            onPicked: (v) => page.tab = v
        }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton { text: qsTr("Import…"); onClicked: page.chooseImport() }
            PushButton { visible: page.tab !== "create"; text: qsTr("Create certificate…"); primary: true; onClicked: page.tab = "create" }
        }
    }

    // ---- importing a file -------------------------------------------------------------------
    Card {
        visible: page.importPath !== ""
        width: parent.width
        padding: 16
        spacing: 12
        Row {
            width: parent.width
            spacing: 12
            CertGlyph { tint: page.importInfo.what === "error" ? page.c.bad : page.c.accent }
            Column {
                width: parent.width - 46
                spacing: 2
                Text { width: parent.width; elide: Text.ElideMiddle; text: page.importInfo.name || page.fileName(page.importPath); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: page.importInfo.text || ""; color: page.importInfo.what === "error" ? page.c.bad : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
        Field {
            id: importPassword
            visible: page.importInfo.what === "password" || text !== ""
            width: 300
            placeholder: qsTr("Password for this file")
            name: qsTr("Password for this file")
            input.echoMode: TextInput.Password
            onAccepted: page.finishImport()
        }
        Item {
            width: parent.width; height: 32
            Row {
                anchors.right: parent.right
                spacing: 10
                PushButton { text: qsTr("Cancel"); onClicked: { page.importPath = ""; importPassword.text = "" } }
                PushButton {
                    visible: page.importInfo.what !== "error"
                    primary: page.importInfo.what !== "authority"
                    danger: page.importInfo.what === "authority"
                    text: ({ password: qsTr("Open"), identity: qsTr("Add to yours"), answer: qsTr("Add certificate"),
                             person: qsTr("Add person"), authority: qsTr("Trust this authority") })[page.importInfo.what] || qsTr("Add")
                    onClicked: page.finishImport()
                }
            }
        }
    }

    // ---- exporting one of yours ---------------------------------------------------------------
    Card {
        visible: page.exporting && page.tab === "yours"
        width: parent.width
        padding: 16
        spacing: 10
        Text { text: qsTr("Export “%1”").arg(page.detail.name || ""); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
        OptionCard {
            title: qsTr("Certificate only (.crt), to give to others")
            note: qsTr("People can encrypt mail to you and check your signatures. Safe to share.")
            on: page.exportFormat === "crt"
            onPicked: page.exportFormat = "crt"
        }
        OptionCard {
            title: qsTr("With the private key (.p12), for another computer or app")
            note: qsTr("Whoever has this file and its password can sign as you and read your encrypted mail. Keep it to yourself.")
            on: page.exportFormat === "p12"
            onPicked: page.exportFormat = "p12"
        }
        Row {
            visible: page.exportFormat === "p12"
            spacing: 10
            Field { id: exportPassword; width: 220; placeholder: qsTr("Password, 8 characters or more"); name: qsTr("Password"); input.echoMode: TextInput.Password }
            Field { id: exportPassword2; width: 220; placeholder: qsTr("The same password again"); name: qsTr("Password again"); input.echoMode: TextInput.Password; onAccepted: page.finishExport() }
        }
        Item {
            width: parent.width; height: 32
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Saved to your Documents folder"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            Row {
                anchors.right: parent.right
                spacing: 10
                PushButton { text: qsTr("Cancel"); onClicked: page.exporting = false }
                PushButton { text: qsTr("Export"); primary: true; onClicked: page.finishExport() }
            }
        }
    }

    // ---- the list and the selected one --------------------------------------------------------
    Row {
        visible: page.tab !== "create"
        width: parent.width
        spacing: 16
        Card {
            id: listCard
            width: Math.round((parent.width - 16) * 0.48)
            Text {
                x: 16; width: parent.width - 32
                topPadding: 12; bottomPadding: 12
                wrapMode: Text.Wrap
                text: ({ yours: qsTr("Certificates with a private key, which prove it’s you."),
                         people: qsTr("Other people’s certificates, so you can encrypt to them and check what they sign. Mail saves them from signed messages."),
                         authorities: qsTr("Authorities vouch for others. Adding one lets it vouch for anyone, so only add ones your organization gives you.") })[page.listKind]
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
            // Long lists (the authorities) scroll inside the card, so the
            // details beside them stay in view
            ListView {
                id: certList
                width: parent.width
                height: Math.min(contentHeight, 600)
                interactive: contentHeight > height
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: page.rows
                delegate: CertRow {
                    required property var modelData
                    required property int index
                    row: modelData
                    on: modelData.id === page.currentId
                    showGroup: modelData.group !== "" && (index === 0 || page.rows[index - 1].group !== modelData.group)
                    onPicked: { page.select(page.listKind, modelData.id); page.exporting = false }
                }
            }
            Text {
                visible: page.rows.length === 0
                x: 16; width: parent.width - 32
                topPadding: 4; bottomPadding: 16
                wrapMode: Text.Wrap
                text: page.listKind === "yours" ? qsTr("None yet. Create one, or import the .p12 file your organization gave you.")
                                                : qsTr("None yet. Mail adds people when they send you signed mail; you can also import a .crt file someone sent you.")
                color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13)
            }
        }
        Card {
            id: detailCard
            width: parent.width - listCard.width - 16
            padding: 18
            spacing: 12
            visible: page.detail.name !== undefined
            Row {
                width: parent.width
                spacing: 12
                CertGlyph { tint: (page.rows.find(r => r.id === page.currentId) || {}).color || page.c.accent }
                Column {
                    width: parent.width - 46
                    Text { width: parent.width; wrapMode: Text.Wrap; text: page.detail.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: page.detail.line || ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            // How much of its life is used
            Column {
                width: parent.width
                spacing: 6
                Rectangle {
                    width: parent.width; height: 6
                    radius: page.c.square ? 0 : 3
                    color: page.c.divider
                    Rectangle {
                        width: Math.max(page.c.square ? 0 : 6, parent.width * (page.detail.used || 0)); height: parent.height
                        radius: parent.radius
                        color: page.kindColor(page.detail.kind)
                    }
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: page.detail.validity || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            }
            Rectangle { width: parent.width; height: 1; color: page.c.divider }
            Repeater {
                model: page.detail.facts || []
                delegate: Row {
                    required property var modelData
                    width: detailCard.width - 36
                    spacing: 12
                    Text { width: 96; wrapMode: Text.Wrap; text: modelData.label; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    Text {
                        width: parent.width - 108
                        wrapMode: modelData.code ? Text.WrapAnywhere : Text.Wrap
                        text: modelData.value
                        color: page.c.text
                        font.family: modelData.code ? page.t.monoFont : page.t.font
                        font.pixelSize: Theme.fs(modelData.code ? 11 : 13)
                    }
                }
            }
            Flow {
                width: parent.width
                spacing: 8
                topPadding: 4
                Repeater {
                    model: page.detail.actions || []
                    delegate: PushButton {
                        required property var modelData
                        text: modelData.label
                        danger: modelData.danger
                        onClicked: page.act(modelData.id)
                    }
                }
            }
        }
    }

    // ---- creating one ----------------------------------------------------------------------------
    Card {
        visible: page.tab === "create"
        width: parent.width
        padding: 20
        spacing: 18
        Text { text: qsTr("Create a certificate"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
        Repeater {
            model: [
                { key: "purpose", label: qsTr("What it’s for"), help: qsTr("You can make more later."), options: [
                    { value: "email", title: qsTr("Signing and encrypting email"), note: qsTr("Mail uses it; people can encrypt to you") },
                    { value: "docs", title: qsTr("Signing documents"), note: qsTr("Zirah Reader signs PDFs with it") },
                    { value: "login", title: qsTr("Logging in to sites and networks"), note: qsTr("Export it into Firefox or the VPN that asks for it") }] },
                { key: "vouch", label: qsTr("Who vouches for it"), help: qsTr("Decides who trusts it."), options: [
                    { value: "org", title: qsTr("My organization"), note: qsTr("Makes a request file for your IT team; you import the certificate they send back") },
                    { value: "self", title: qsTr("Nobody: make my own"), note: qsTr("Self-made. Fine for testing, or for people who trust you directly") }] },
                { key: "key", label: qsTr("Key"), help: qsTr("Recommended suits nearly everyone."), options: [
                    { value: "ec", title: qsTr("Recommended: ECDSA P-256"), note: qsTr("Small and fast; current mail apps and browsers support it") },
                    { value: "rsa", title: qsTr("Most compatible: RSA 3072"), note: qsTr("For older systems, and organizations that ask for RSA") }] }
            ]
            delegate: Row {
                required property var modelData
                width: parent.width
                spacing: 16
                Column {
                    width: 190
                    spacing: 2
                    Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.label; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.help; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                }
                Column {
                    id: optionColumn
                    readonly property string key: modelData.key
                    width: parent.width - 206
                    spacing: 8
                    Repeater {
                        model: modelData.options
                        delegate: OptionCard {
                            required property var modelData
                            title: modelData.title
                            note: modelData.note
                            on: (optionColumn.key === "purpose" ? page.createPurpose : (optionColumn.key === "vouch" ? page.createVouch : page.createKey)) === modelData.value
                            onPicked: {
                                if (optionColumn.key === "purpose") page.createPurpose = modelData.value
                                else if (optionColumn.key === "vouch") page.createVouch = modelData.value
                                else page.createKey = modelData.value
                            }
                        }
                    }
                }
            }
        }
        Row {
            width: parent.width
            spacing: 16
            Column {
                width: 190
                spacing: 2
                Text { text: qsTr("Name and email"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("As people should see them."); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            }
            Row {
                spacing: 12
                Column {
                    spacing: 4
                    Text { text: qsTr("Name"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    Field { id: nameField; width: 240; placeholder: "Alex Morgan"; name: qsTr("Name") }
                }
                Column {
                    spacing: 4
                    Text { text: page.createPurpose === "email" ? qsTr("Email") : qsTr("Email (optional)"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    Field { id: emailField; width: 260; placeholder: "alex@example.com"; name: qsTr("Email"); onAccepted: page.doCreate() }
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: page.c.divider }
        Item {
            width: parent.width
            height: Math.max(keyNote.implicitHeight, 32)
            Row {
                id: keyNote
                width: parent.width - createButtons.width - 20
                spacing: 8
                PathIcon { y: 1; size: 16; path: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"; color: page.c.ok }
                Text {
                    width: parent.width - 24
                    wrapMode: Text.Wrap
                    text: qsTr("Your private key is made here and never leaves this computer unless you export it. Only your account can read it.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Row {
                id: createButtons
                anchors.right: parent.right
                spacing: 10
                PushButton { text: qsTr("Cancel"); onClicked: page.tab = "yours" }
                PushButton { text: page.createVouch === "org" ? qsTr("Make request file") : qsTr("Create certificate"); primary: true; onClicked: page.doCreate() }
            }
        }
    }
}
