import QtQuick
import Zirah.Ui
import Zirah.Shell
import "SearchSettings.js" as SearchSettings

// The right half of the search box: what the picked row is. A file's words
// around the first match (the index's copy, read by the sealed reader: the
// shell never opens the file itself), a spreadsheet's first rows, a photo's
// thumbnail and details; an app; a setting with its switch; a sum; and with
// nothing typed, today's line of what you used.
Item {
    id: pane
    property var view: null
    property var row: null
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property var p: Search.preview || {}
    readonly property string kind: row ? row.kind : (view && view.empty ? "recent" : "nothing")
    clip: true

    component Head: Text {
        color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold; font.letterSpacing: 0.6
    }
    component Body: Text {
        color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(12); wrapMode: Text.Wrap
    }
    component Card: Rectangle {
        radius: pane.t.popRadius > 0 ? 9 : 0
        color: pane.mono ? "#FFFFFF" : pane.t.cardBg
        border.width: pane.mono ? 1.5 : 1
        border.color: pane.mono ? "#000000" : pane.t.cardBorder
    }

    // ---- a file -------------------------------------------------------------------------------
    Item {
        anchors.fill: parent
        visible: pane.kind === "file" || pane.kind === "inside"
        readonly property var f: pane.row || {}
        Row {
            id: fileHead
            width: parent.width; height: 46
            spacing: 12
            SearchBadge { anchors.verticalCenter: parent.verticalCenter; size: 36; name: parent.parent.f.name || ""; filter: parent.parent.f.filter || ""; thumb: "" }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 48 - matchText.width - 12
                Text { width: parent.width; elide: Text.ElideMiddle; text: pane.row ? (pane.row.name || "") : ""; color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: {
                        const f = pane.row || {}, v = pane.view
                        if (!v) return ""
                        const bits = [f.where || "", v.size(f.size), f.mtime ? qsTr("changed %1").arg(v.when(f.mtime)) : ""]
                        if ((pane.p.meta || {}).pages > 1) bits.splice(1, 0, qsTr("%1 pages").arg(pane.p.meta.pages))
                        return bits.filter(x => x).join(" · ")
                    }
                    color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Text {
                id: matchText
                anchors.verticalCenter: parent.verticalCenter
                visible: (pane.p.matches || 0) > 0
                text: ((pane.p.matches || 0) === 1 ? qsTr("1 match") : qsTr("%1 matches").arg(pane.p.matches || 0))
                color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        Card {
            id: page
            y: fileHead.height + 8
            width: parent.width; height: parent.height - y - fileButtons.height - 14
            readonly property var meta: pane.p.meta || {}
            readonly property bool isPicture: (pane.row || {}).filter === "picture"
            readonly property bool hasTable: (meta.table || []).length > 0
            // A photo: its thumbnail and details
            Image {
                id: photo
                visible: page.isPicture && status === Image.Ready
                anchors.top: parent.top; anchors.topMargin: 14; anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width - 28; height: parent.height - 70
                fillMode: Image.PreserveAspectFit
                source: pane.p.thumb ? "file://" + pane.p.thumb : ""
                asynchronous: true
            }
            Text {
                visible: page.isPicture
                anchors.bottom: parent.bottom; anchors.bottomMargin: 14; anchors.horizontalCenter: parent.horizontalCenter
                text: [page.meta.camera || "", page.meta.taken ? Say.date(new Date(page.meta.taken), "d MMM yyyy, HH:mm") : "", page.meta.size || ""].filter(x => x).join(" · ")
                color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(11)
            }
            // A spreadsheet: its first rows, as a table
            Flickable {
                visible: page.hasTable && !page.isPicture
                anchors.fill: parent; anchors.margins: 12
                clip: true
                contentWidth: table.width; contentHeight: table.height
                boundsBehavior: Flickable.StopAtBounds
                Grid {
                    id: table
                    readonly property var rows: (page.meta.table || []).slice(0, 24)
                    readonly property int cols: Math.min(8, Math.max(1, ...rows.map(r => r.length)))
                    columns: cols + 1
                    Repeater {
                        model: (table.rows.length + 1) * (table.cols + 1)
                        delegate: Rectangle {
                            required property int index
                            readonly property int r: Math.floor(index / (table.cols + 1))
                            readonly property int c: index % (table.cols + 1)
                            readonly property string value: r === 0 ? (c === 0 ? "" : String.fromCharCode(64 + c)) : (c === 0 ? String(r) : String((table.rows[r - 1] || [])[c - 1] || ""))
                            readonly property bool found: pane.view && pane.view.query !== "" && value.toLowerCase().indexOf(pane.view.query.toLowerCase()) >= 0
                            width: c === 0 ? 26 : Math.max(64, Math.min(130, (page.width - 50) / table.cols)); height: 22
                            color: r === 0 || c === 0 ? (pane.mono ? "#FFFFFF" : Qt.alpha(pane.t.text, 0.05)) : (found ? (pane.mono ? "#000000" : "#FDE68A") : "transparent")
                            border.width: 1; border.color: Qt.alpha(pane.t.text, 0.1)
                            Text {
                                anchors.fill: parent; anchors.leftMargin: 5; anchors.rightMargin: 5
                                verticalAlignment: Text.AlignVCenter
                                horizontalAlignment: (r === 0 || c === 0) ? Text.AlignHCenter : (isNaN(Number(parent.value)) || parent.value === "" ? Text.AlignLeft : Text.AlignRight)
                                text: parent.value; elide: Text.ElideRight
                                color: parent.found && pane.mono ? "#FFFFFF" : (r === 0 || c === 0 ? pane.t.muted : pane.t.text)
                                font.family: pane.t.font; font.pixelSize: Theme.fs(10.5); font.weight: r === 1 ? Font.DemiBold : Font.Normal
                            }
                        }
                    }
                }
            }
            // Words: the page with the match, marked
            Flickable {
                visible: !page.hasTable && !page.isPicture
                anchors.fill: parent; anchors.margins: 16
                clip: true
                contentHeight: words.height
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: words
                    width: parent.width
                    spacing: 8
                    Text {
                        visible: (pane.p.page || 0) > 0 && (pane.p.meta || {}).pages > 1
                        text: qsTr("%1 · page %2 of %3").arg(pane.p.name || "").arg(pane.p.page).arg((pane.p.meta || {}).pages)
                        color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(10.5)
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        textFormat: Text.RichText
                        text: {
                            if (!pane.p.path) return ""
                            if (pane.p.text) return pane.view ? pane.view.marked(pane.p.text) : pane.p.text
                            if (pane.p.done === 0) return "<i>" + qsTr("Search hasn’t read this file’s words yet; it’s found by its name for now.") + "</i>"
                            if ((pane.p.meta || {}).artist) return pane.view.esc([pane.p.meta.artist, pane.p.meta.album, pane.p.meta.year].filter(x => x).join(" · "))
                            return "<i>" + qsTr("Found by its name. Search doesn’t read inside this kind of file.") + "</i>"
                        }
                        color: pane.t.text
                        font.family: (pane.row || {}).filter === "code" ? pane.t.monoFont || "monospace" : "serif"
                        font.pixelSize: Theme.fs(12.5)
                        lineHeight: 1.25
                    }
                }
            }
        }
        Row {
            id: fileButtons
            anchors.bottom: parent.bottom; anchors.right: parent.right
            height: 32
            spacing: 8
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, page.width - showBtn.width - openBtn.width - 24)
                elide: Text.ElideRight
                text: (pane.row || {}).filter === "pdf" && pane.kind === "inside" ? qsTr("Zirah Reader opens it at this page, with the words marked.") : ""
                color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(10.5)
            }
            FButton {
                id: showBtn; text: qsTr("Show in Files"); onClicked: pane.view.activate(pane.row, true)
                HoverHandler { id: showHover }
                HoverTip { target: showBtn; hovered: showHover.hovered; text: showBtn.text + " (Ctrl+Enter)" }
            }
            FButton {
                id: openBtn
                primary: true
                text: (pane.row || {}).filter === "pdf" && pane.kind === "inside" && (pane.p.page || 0) > 1 ? qsTr("Open at page %1").arg(pane.p.page) : qsTr("Open")
                onClicked: pane.view.activate(pane.row, false)
                HoverHandler { id: openHover }
                HoverTip { target: openBtn; hovered: openHover.hovered; text: openBtn.text + " (Enter)" }
            }
        }
    }

    // ---- an app -------------------------------------------------------------------------------------
    Column {
        visible: pane.kind === "app"
        anchors.centerIn: parent
        width: parent.width - 40
        spacing: 12
        // only an app row's app: a Control Panel tile's row has its app as a name ("app": "org.zirah.X")
        readonly property var a: pane.kind === "app" && pane.row && pane.row.app ? pane.row.app : null
        AppTile {
            anchors.horizontalCenter: parent.horizontalCenter
            appId: parent.a ? (parent.a.id || "") : ""; icon: parent.a ? (parent.a.icon || "") : ""; size: 72
            badge: parent.a ? (parent.a.boxLetter || "") : ""; badgeColor: parent.a ? (parent.a.boxHue || "#64748B") : "#64748B"
        }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: parent.a ? (parent.a.name || "") : ""; color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
        Body { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: parent.a ? (parent.a.comment || "") : ""; color: pane.t.muted }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            FButton {
                text: parent.parent.a && Shell.pinned.indexOf(parent.parent.a.id) >= 0 ? qsTr("Remove from dock") : qsTr("Keep in dock")
                onClicked: if (parent.parent.a) Shell.togglePinned(parent.parent.a.id)
            }
            FButton {
                id: appOpenBtn
                primary: true; text: qsTr("Open"); onClicked: pane.view.activate(pane.row, false)
                HoverHandler { id: appOpenHover }
                HoverTip { target: appOpenBtn; hovered: appOpenHover.hovered; text: appOpenBtn.text + " (Enter)" }
            }
        }
    }

    // ---- a setting ---------------------------------------------------------------------------------------
    Item {
        id: setPane
        anchors.fill: parent
        visible: pane.kind === "setting"
        readonly property var s: pane.kind === "setting" ? pane.row : ({})
        readonly property bool on: s.inPlace ? pane.view.inPlaceValue(s.inPlace) : false
        Row {
            id: setHead
            width: parent.width; height: 46
            spacing: 12
            FxIcon { visible: !setPane.s.app; anchors.verticalCenter: parent.verticalCenter; iconId: setPane.s.app ? "" : (setPane.s.icon || ""); size: 36 }
            // A Control Panel tile that opens an app: the app's own icon
            AppTile { visible: !!setPane.s.app; anchors.verticalCenter: parent.verticalCenter; appId: setPane.s.app || ""; size: 36 }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 48 - 60
                Text { text: parent.parent.parent.s.where || ""; color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(11) }
                Text { text: parent.parent.parent.s.label || ""; color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
            }
            FSwitch {
                anchors.verticalCenter: parent.verticalCenter
                visible: !!parent.parent.s.inPlace
                checked: parent.parent.on
                onToggled: pane.view.toggleInPlace(parent.parent.s.inPlace)
            }
        }
        // What it does, pictured: warm for night light, dark for the dark look, a moon for Do Not Disturb
        Rectangle {
            id: setPicture
            visible: !!parent.s.inPlace
            y: setHead.height + 10
            width: parent.width; height: 120
            radius: pane.t.popRadius > 0 ? 10 : 0
            border.width: pane.mono ? 1.5 : 0; border.color: "#000000"
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: pane.mono ? "#FFFFFF" : ({ night: "#93C5FD", dark: "#F8FAFC", dnd: "#1E1B4B", wifi: "#CFFAFE", bt: "#E0E7FF", motion: "#FCE7F3" })[setPane.s.inPlace] || "#E2E8F0" }
                GradientStop { position: 1; color: pane.mono ? "#FFFFFF" : ({ night: "#F59E0B", dark: "#0F172A", dnd: "#312E81", wifi: "#0E7490", bt: "#3730A3", motion: "#BE185D" })[setPane.s.inPlace] || "#94A3B8" }
            }
            Text {
                x: 16; y: 14
                text: parent.parent.on ? qsTr("On now") : qsTr("Off")
                color: pane.mono ? "#000000" : "#FFFFFF"; style: pane.mono ? Text.Normal : Text.Raised; styleColor: Qt.rgba(0, 0, 0, 0.25)
                font.family: pane.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold
            }
            Text {
                x: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
                width: parent.width - 32; wrapMode: Text.Wrap
                text: parent.parent.s.detail || ""
                color: pane.mono ? "#000000" : "#FFFFFF"
                font.family: pane.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Body {
            y: (parent.s.inPlace ? setPicture.y + setPicture.height : setHead.height) + 14
            width: parent.width
            text: parent.s.inPlace ? qsTr("Changes here work at once, as in Control Panel. Settings that need the administrator’s password open Control Panel instead.")
                                   : (parent.s.detail || "") + "\n\n" + qsTr("Enter opens it in Control Panel.")
            color: pane.t.muted
        }
        FButton {
            anchors.bottom: parent.bottom; anchors.right: parent.right
            text: parent.s.app ? qsTr("Open") : qsTr("Open in Control Panel")
            primary: !parent.s.inPlace
            onClicked: pane.view.activate(Object.assign({}, pane.row, { inPlace: "" }), true)
        }
    }

    // ---- Lend this computer… (lendshell.h): their desktop, pictured with the brass wash and the Lent tag ----
    Item {
        id: lendPane
        anchors.fill: parent
        visible: pane.kind === "lend"
        readonly property var s: pane.kind === "lend" ? pane.row : ({})
        readonly property bool repair: s.start === "repair"
        readonly property string tagText: repair ? qsTr("Lent · Others: Repair shop")
                                                 : qsTr("Lent · until %1").arg(Lend.timeText(Math.floor(Date.now() / 1000) + 3600))
        readonly property var kinds: [{ id: "friend", label: qsTr("A friend") }, { id: "child", label: qsTr("A child") },
                                      { id: "partner", label: qsTr("Partner") }, { id: "others", label: qsTr("Others") }]
        Row {
            id: lendHead
            width: parent.width; height: 46
            spacing: 12
            LendKeyBadge { anchors.verticalCenter: parent.verticalCenter; size: 36 }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 48
                Text { text: qsTr("Power card"); color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(11) }
                Text { width: parent.width; elide: Text.ElideRight; text: lendPane.s.label || ""; color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
            }
        }
        // Their desktop: your wallpaper with the brass wash, the bar's brass line and the Lent tag
        Rectangle {
            id: lendPicture
            y: lendHead.height + 10
            width: parent.width; height: 128
            radius: pane.t.popRadius > 0 ? 10 : 0
            color: pane.mono ? "#000000" : "#1E293B"
            Accessible.role: Accessible.Graphic
            Accessible.name: lendPane.tagText
            // (made only while it shows: the wallpaper is decoded again for it)
            Loader {
                anchors.fill: parent; anchors.margins: pane.mono ? 2 : 3
                active: lendPane.visible
                sourceComponent: Item {
                clip: true
                Wallpaper { anchors.fill: parent }
                LentWash { anchors.fill: parent }
                Rectangle {
                    width: parent.width; height: 22
                    color: pane.t.barSolid
                    Rectangle {
                        visible: !pane.mono
                        anchors.top: parent.bottom
                        width: parent.width; height: 2
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: LendLook.brass2 }
                            GradientStop { position: 0.5; color: LendLook.brass }
                            GradientStop { position: 1; color: LendLook.brass2 }
                        }
                    }
                    Rectangle { visible: pane.mono; anchors.top: parent.bottom; width: parent.width; height: 2; color: pane.t.text }
                }
                LendTagPill {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 3
                    fontSize: 10
                    text: lendPane.tagText
                }
                // Your things, locked away behind it
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                    width: lockedRow.implicitWidth + 20; height: 26
                    radius: pane.t.popRadius > 0 ? 13 : 0
                    color: pane.mono ? pane.t.popSolid : Qt.alpha(pane.t.popSolid, 0.92)
                    border.width: pane.mono ? 1.5 : 0; border.color: pane.t.text
                    Row {
                        id: lockedRow
                        anchors.centerIn: parent
                        spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; color: pane.t.muted; path: LendLook.lockPath }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Your things stay locked away"); color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium }
                    }
                }
                }
            }
        }
        // Who it can be lent to; it starts on the one picked
        Flow {
            id: lendKinds
            y: lendPicture.y + lendPicture.height + 12
            width: parent.width
            spacing: 6
            Repeater {
                model: lendPane.kinds
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool on: lendPane.repair ? modelData.id === "others" : modelData.id === "friend"
                    width: kindText.implicitWidth + 18; height: 24
                    radius: pane.t.popRadius > 0 ? 12 : 0
                    color: on ? LendLook.pickedBg : "transparent"
                    border.width: on ? (pane.mono ? 2 : 1.5) : 1
                    border.color: on ? LendLook.pickedBorder : pane.t.divider
                    Text {
                        id: kindText
                        anchors.centerIn: parent
                        text: parent.modelData.id === "others" && lendPane.repair ? qsTr("Others › Repair shop") : parent.modelData.label
                        color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(11.5); font.weight: parent.on ? Font.DemiBold : Font.Normal
                    }
                }
            }
        }
        Body {
            id: lendBody
            y: lendKinds.y + lendKinds.height + 12
            width: parent.width
            text: (lendPane.s.detail || "") + "\n\n" + qsTr("Enter opens the Lend sheet. Nothing is lent before your password.")
            color: pane.t.muted
        }
        // What stays yours, as the sheet shows it (made only while it shows)
        Loader {
            y: lendBody.y + lendBody.height + 16
            width: parent.width
            active: lendPane.visible
            sourceComponent: Column {
                spacing: 8
                Head { text: qsTr("What stays yours"); font.capitalization: Font.AllUppercase }
                Row {
                    spacing: 10
                    LendSealed { icon: "documents"; label: qsTr("Your files"); size: 30; tileWidth: 70 }
                    LendSealed { icon: "passwords"; label: qsTr("Passwords"); size: 30; tileWidth: 70 }
                    LendSealed { icon: "mail"; label: qsTr("Mail"); size: 30; tileWidth: 70 }
                    LendSealed { icon: "webapps"; label: qsTr("Your browser"); size: 30; tileWidth: 70 }
                    LendSealed { icon: "backup"; label: qsTr("Backup"); size: 30; tileWidth: 70 }
                }
            }
        }
        FButton {
            anchors.bottom: parent.bottom; anchors.right: parent.right
            primary: true
            text: lendPane.s.label || ""
            onClicked: pane.view.activate(pane.row, false)
        }
    }

    // ---- a sum ---------------------------------------------------------------------------------------------
    Item {
        anchors.fill: parent
        visible: pane.kind === "sum"
        readonly property var s: pane.kind === "sum" ? pane.row : ({})
        Rectangle {
            id: sumCard
            width: parent.width; height: 116
            radius: pane.t.popRadius > 0 ? 10 : 0
            color: pane.mono ? "#FFFFFF" : Qt.alpha(pane.t.accent, pane.t.dark ? 0.18 : 0.08)
            border.width: pane.mono ? 1.5 : 1; border.color: pane.mono ? "#000000" : Qt.alpha(pane.t.accent, 0.3)
            Text { x: 16; y: 14; text: (parent.parent.s.expr || "") + " ="; color: pane.t.muted; font.family: pane.t.monoFont || "monospace"; font.pixelSize: Theme.fs(12) }
            Text {
                x: 16; y: 34; width: parent.width - 32; elide: Text.ElideRight
                text: parent.parent.s.refused ? qsTr("Not here") : (parent.parent.s.result || "")
                color: pane.mono ? "#000000" : pane.t.accent; font.family: pane.t.font; font.pixelSize: Theme.fs(34); font.weight: Font.Bold
            }
            Text {
                x: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 12; width: parent.width - 32; wrapMode: Text.Wrap
                text: parent.parent.s.refused ? parent.parent.s.refused : qsTr("Enter copies it · worked out on this computer, like Calculator")
                color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        Head { id: sumAlso; y: sumCard.height + 14; text: qsTr("IT ALSO UNDERSTANDS") }
        Grid {
            y: sumAlso.y + 20
            width: parent.width
            columns: 2; columnSpacing: 8; rowSpacing: 8
            Repeater {
                model: [[qsTr("Units"), "5 ft 11 in in cm", "180.34 cm"], [qsTr("Dates"), "days until 25 Dec", (function () { const n = new Date(), x = new Date(n.getFullYear() + (n.getMonth() === 11 && n.getDate() > 25 ? 1 : 0), 11, 25); const d = Math.ceil((x - new Date(n.getFullYear(), n.getMonth(), n.getDate())) / 86400000); return d === 1 ? qsTr("1 day") : qsTr("%1 days").arg(d) })()],
                        [qsTr("Time zones"), "15:00 London in Tokyo", "00:00"], [qsTr("Numbers"), "0x1F in decimal", "31"],
                        [qsTr("Percent"), "4,200 − 15%", "3,570"], [qsTr("Currencies"), "50 GBP in EUR", qsTr("Not here: rates need the internet")]]
                delegate: Card {
                    required property var modelData
                    width: (parent.width - 8) / 2; height: 54
                    Text { x: 10; y: 7; text: modelData[0].toUpperCase(); color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(9); font.weight: Font.DemiBold }
                    Text { x: 10; y: 21; text: modelData[1]; color: pane.t.text; font.family: pane.t.monoFont || "monospace"; font.pixelSize: Theme.fs(10.5) }
                    Text { x: 10; y: 36; width: parent.width - 20; elide: Text.ElideRight; text: modelData[2]; color: pane.mono ? "#000000" : pane.t.accent; font.family: pane.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                }
            }
        }
        Row {
            anchors.bottom: parent.bottom; anchors.right: parent.right
            spacing: 8
            FButton {
                id: calcBtn
                text: qsTr("Open in Calculator"); onClicked: pane.view.activate(pane.row, true)
                HoverHandler { id: calcHover }
                HoverTip { target: calcBtn; hovered: calcHover.hovered; text: calcBtn.text + " (Ctrl+Enter)" }
            }
            FButton {
                id: copyBtn
                primary: true; visible: !parent.parent.s.refused; text: qsTr("Copy %1").arg(parent.parent.s.copy || ""); onClicked: pane.view.activate(pane.row, false)
                HoverHandler { id: copyHover }
                HoverTip { target: copyBtn; hovered: copyHover.hovered; text: copyBtn.text + " (Enter)" }
            }
        }
    }

    // ---- Ask Professor -------------------------------------------------------------------------------------------
    Column {
        visible: pane.kind === "ask"
        width: parent.width
        spacing: 10
        Rectangle {
            width: parent.width; height: 132
            radius: pane.t.popRadius > 0 ? 10 : 0
            color: AiLook.mono ? "#FFFFFF" : AiLook.mid
            border.width: AiLook.mono ? 2 : 0; border.color: "#000000"
            PathIcon { x: 16; y: 16; size: 22; lineWidth: 1.9; color: AiLook.mono ? "#000000" : "#FFFFFF"; path: AiLook.sparkle }
            Text { x: 48; y: 16; text: qsTr("Hand the professor your words?"); color: AiLook.mono ? "#000000" : "#FFFFFF"; font.family: pane.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
            Text {
                x: 16; y: 48; width: parent.width - 32; wrapMode: Text.Wrap
                text: qsTr("He would answer “%1” here on this computer, or do it with an Undo. He gets your words and nothing from search’s index.").arg(pane.view ? pane.view.query : "")
                color: AiLook.mono ? "#000000" : "#FFFFFF"; font.family: pane.t.font; font.pixelSize: Theme.fs(12)
            }
            FButton { x: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 12; text: qsTr("Ask Professor"); onClicked: pane.view.launcher.askZirah() }
        }
        Repeater {
            model: [[qsTr("Search never feeds the AI"), qsTr("The index, your recent things and the other results stay out of it.")],
                    [qsTr("You hand it your words"), qsTr("Only after you press Tab or the button; the professor keeps his own log.")],
                    [qsTr("Professor’s AI off? No Ask row"), qsTr("Search works the same; this row and this preview aren’t there.")]]
            delegate: Card {
                required property var modelData
                width: pane.width; height: 46
                Text { x: 12; y: 7; text: modelData[0]; color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Text { x: 12; y: 25; width: parent.width - 24; elide: Text.ElideRight; text: modelData[1]; color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(10.5) }
            }
        }
    }

    // ---- Mail, a suggestion, something not searched ----------------------------------------------------------------
    Column {
        visible: pane.kind === "mail" || pane.kind === "suggest" || pane.kind === "notsearched"
        anchors.centerIn: parent
        width: parent.width - 40
        spacing: 10
        Body {
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            text: pane.kind === "mail" ? qsTr("Search Mail for “%1”").arg(pane.row ? pane.row.text : "")
                  : pane.kind === "suggest" ? qsTr("Did you mean “%1”?").arg(pane.row ? pane.row.text : "")
                  : (pane.row ? pane.row.title || "" : "")
        }
        Body {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; color: pane.t.muted
            text: pane.kind === "mail" ? qsTr("Your mail is never in search’s index. Mail searches its own messages, on this computer and on your mail server.")
                  : pane.kind === "suggest" ? qsTr("A spelling made from words in your own files. Enter searches for it.")
                  : (pane.row ? pane.row.detail || "" : "")
        }
    }

    // ---- a workflow (workflowbridge.h) ------------------------------------------------------------------------
    Column {
        visible: pane.kind === "workflow"
        anchors.centerIn: parent
        width: parent.width - 40
        spacing: 10
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 56; height: 56
            radius: pane.t.popRadius > 0 ? 14 : 0
            readonly property string hue: pane.row && /^#[0-9A-Fa-f]{6}$/.test(pane.row.hue || "") ? pane.row.hue : "#0F766E"
            color: pane.t.style === "mono" ? "#FFFFFF" : hue
            border.width: pane.t.style === "mono" ? 1 : 0
            border.color: "#000000"
            PathIcon { anchors.centerIn: parent; size: 30; lineWidth: 1.9; color: pane.t.style === "mono" ? "#000000" : "#FFFFFF"; path: "M3.5 4h7v6h-7z M3.5 14h7v6h-7z M13.5 9h7v6h-7z M10.5 7h1.5v5h1.5 M10.5 17h1.5v-5" }
        }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: pane.row ? pane.row.label || "" : ""
            color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        }
        Body {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; color: pane.t.muted
            textFormat: Text.PlainText
            text: pane.row && pane.row.keys ? qsTr("Enter runs it, on this computer. Its keys: %1").arg(pane.row.keys) : qsTr("Enter runs it, on this computer.")
        }
    }

    // ---- nothing found ----------------------------------------------------------------------------------------
    Column {
        visible: pane.kind === "nothing" && pane.view && pane.view.query !== ""
        anchors.centerIn: parent
        width: parent.width - 40
        spacing: 10
        PathIcon {
            anchors.horizontalCenter: parent.horizontalCenter
            size: 64; lineWidth: 1.2; color: pane.mono ? "#000000" : pane.t.accent
            path: "M6 3h9l4 4v14H6z M15 3v4h4 M11.5 10a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7z M14 16l3 3"
        }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            text: qsTr("No matches for “%1”").arg(pane.view ? pane.view.query : "")
            color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        }
        Body {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; color: pane.t.muted
            text: qsTr("Searched %1 files, %2 apps and %3 settings on this computer.")
                  .arg(Number((Search.status || {}).files || 0).toLocaleString(Qt.locale(), "f", 0)).arg(Shell.apps.length).arg(SearchSettings.count())
        }
        Card {
            width: parent.width; height: 56
            Text { x: 12; y: 9; text: qsTr("Search the web instead?"); color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Text { x: 12; y: 28; width: parent.width - webBtn.width - 36; elide: Text.ElideRight; text: qsTr("Search itself never goes online. This opens Firefox with these words."); color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(10.5) }
            FButton { id: webBtn; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Search in Firefox"); onClicked: { Search.searchWeb(pane.view.query); Shell.closePanels() } }
        }
    }

    // ---- recent: today's line, the last files, and what's kept -----------------------------------------------------
    Item {
        anchors.fill: parent
        visible: pane.kind === "recent"
        readonly property var rec: Search.recent || {}
        Head { text: qsTr("TODAY") }
        Card {
            id: todayCard
            y: 18; width: parent.width; height: 92
            readonly property real nowH: new Date().getHours() + new Date().getMinutes() / 60
            // The day from 06:00, or from midnight for the early hours
            readonly property real fromH: nowH < 6 ? 0 : 6
            readonly property real toH: nowH < 6 ? 12 : 23
            function xOf(h) { return 14 + (width - 28) * Math.max(0, Math.min(1, (h - fromH) / (toH - fromH))) }
            Rectangle { x: 14; y: 44; width: parent.width - 28; height: 1; color: pane.t.divider }
            Repeater {
                model: ((parent.parent.rec.today) || [])
                delegate: Rectangle {
                    required property var modelData
                    readonly property var d: new Date(modelData.at * 1000)
                    readonly property real h: d.getHours() + d.getMinutes() / 60
                    readonly property int lane: ({ file: 0, app: 1, setting: 2 })[modelData.kind] || 0
                    x: todayCard.xOf(h) - 4; y: 26 + lane * 10
                    width: 8; height: 8; radius: 4
                    color: pane.mono ? "#000000" : ({ file: "#2563EB", app: "#16A34A", setting: "#9333EA" })[modelData.kind] || pane.t.accent
                }
            }
            Rectangle { x: todayCard.xOf(todayCard.nowH); y: 16; width: 1.5; height: 44; color: pane.mono ? "#000000" : pane.t.accent }
            Text { x: todayCard.xOf(todayCard.nowH) + 4; y: 12; text: qsTr("now"); color: pane.mono ? "#000000" : pane.t.accent; font.family: pane.t.font; font.pixelSize: Theme.fs(9) }
            Repeater {
                model: todayCard.fromH === 0 ? [0, 3, 6, 9, 12] : [6, 10, 14, 18, 22]
                delegate: Text {
                    required property var modelData
                    x: todayCard.xOf(modelData) - width / 2; y: 50
                    text: (modelData < 10 ? "0" : "") + modelData + ":00"
                    color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(9)
                }
            }
            Row {
                x: 14; anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                spacing: 12
                Repeater {
                    model: [[qsTr("Files"), "#2563EB"], [qsTr("Apps"), "#16A34A"], [qsTr("Settings"), "#9333EA"]]
                    delegate: Row {
                        required property var modelData
                        spacing: 4
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: 3.5; color: pane.mono ? "#000000" : modelData[1] }
                        Text { text: modelData[0]; color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(9.5) }
                    }
                }
            }
        }
        Row {
            id: recentTiles
            y: todayCard.y + todayCard.height + 12
            width: parent.width
            spacing: 8
            Repeater {
                model: (parent.parent.rec.files || []).slice(0, 4)
                delegate: Column {
                    required property var modelData
                    width: (recentTiles.width - 24) / 4
                    spacing: 4
                    Card {
                        width: parent.width; height: 74
                        clip: true
                        SearchBadge { anchors.centerIn: parent; size: modelData.thumb ? parent.height - 4 : 34; width: modelData.thumb ? parent.width - 4 : 34
                                      name: modelData.name || ""; filter: modelData.filter || ""; thumb: modelData.thumb || "" }
                    }
                    Text { width: parent.width; elide: Text.ElideMiddle; text: modelData.name || ""; color: pane.t.text; font.family: pane.t.font; font.pixelSize: Theme.fs(10) }
                    Text { width: parent.width; elide: Text.ElideRight; text: pane.view ? pane.view.when(modelData.at) : ""; color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(9.5) }
                }
            }
        }
        Card {
            anchors.bottom: parent.bottom
            width: parent.width; height: 52
            PathIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 18; color: pane.mono ? "#000000" : pane.t.accent; path: "M12 7v5l3 2 M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z" }
            Text {
                x: 40; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 40 - clearBtn.width - 22; wrapMode: Text.Wrap
                text: (parent.parent.rec.keepDays || 30) > 0
                      ? qsTr("Recent things stay on this computer for %1 days. Private windows, Passwords and anything you left out of search never show here.").arg(parent.parent.rec.keepDays || 30)
                      : qsTr("Recent things aren’t kept (Control Panel › Search).")
                color: pane.t.muted; font.family: pane.t.font; font.pixelSize: Theme.fs(10.5)
            }
            FButton { id: clearBtn; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Clear recent"); onClicked: Search.clearRecent() }
        }
    }
}
