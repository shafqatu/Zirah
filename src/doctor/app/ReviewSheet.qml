import QtQuick
import Zirah.Ui
import Zirah.Doctor

// "Before anything goes" (board DoctorClean, "Review sheet"): everything Doctor
// would remove, how big it is, where it goes and how to get it back. Nothing
// goes until the person presses the button; anything that can't be undone is
// unticked and asked about once more. Space, Copies and Temporary files use it:
//   ReviewSheet { id: review; parent: page; onChosen: (keys) => SpaceCheck.remove(keys) }
//   review.show(SpaceCheck.review("safe"), qsTr("…"))
// Rows: { key, area, icon, name, detail, bytes, size, where: gone|held|trash|good|opens,
//         back, ticked, admin, path?, files? } (app/space.h)
Sheet {
    id: sheet
    property var rows: []
    property var ticks: ({})            // key → ticked
    property string intro: ""
    property bool everyFile: false
    signal chosen(var keys)
    title: qsTr("Before anything goes")
    sheetWidth: 880

    function show(list, words) {
        const t = {}
        for (const r of list) t[r.key] = r.ticked === true
        rows = list
        ticks = t
        intro = words || qsTr("Here is everything Doctor would remove, how big it is, and how you’d get it back.")
        everyFile = false
        open()
    }
    function tick(key, on) {
        const t = Object.assign({}, ticks)
        t[key] = on
        ticks = t
    }

    // ---- what's ticked, added up ----
    readonly property var picked: rows.filter(r => ticks[r.key] === true)
    readonly property int count: picked.length
    readonly property real nowBytes: sum(picked.filter(r => r.where === "gone" || r.where === "good"))
    readonly property real heldBytes: sum(picked.filter(r => r.where === "held"))
    readonly property real trashBytes: sum(picked.filter(r => r.where === "trash"))
    readonly property bool allTrash: count > 0 && picked.every(r => r.where === "trash")
    readonly property var admin: picked.filter(r => r.admin === true)
    readonly property var forGood: picked.filter(r => r.where === "good")
    readonly property bool anyFiles: rows.some(r => (r.files && r.files.length > 0) || (r.path || "") !== "")
    readonly property string until: new Date(Date.now() + 30 * 86400000).toLocaleDateString(Qt.locale(), "d MMM")
    readonly property bool roomy: width > 0 && Math.min(sheetWidth, width - 40) - 44 >= 700
    function sum(list) { let n = 0; for (const r of list) n += Number(r.bytes) || 0; return n }

    function summary() {
        const now = Doctor.size(nowBytes), held = Doctor.size(heldBytes)
        let words = ""
        if (nowBytes > 0 && heldBytes > 0) words = qsTr("<b>Frees %1 now</b>, and %2 more on %3, when the Doctor’s log lets them go.").arg(now).arg(held).arg(until)
        else if (nowBytes > 0) words = qsTr("<b>Frees %1 now.</b>").arg(now)
        else if (heldBytes > 0) words = qsTr("<b>Frees %1 on %2</b>, when the Doctor’s log lets it go. Until then you can undo it.").arg(held).arg(until)
        if (trashBytes > 0) words += (words !== "" ? " " : "") + qsTr("%1 goes to the Trash: that space comes back when the Trash is emptied.").arg(Doctor.size(trashBytes))
        if (count === 0) words = qsTr("Nothing is ticked.")
        return words
    }
    function adminWords() {
        if (admin.length === 1) return qsTr("%1 belongs to the system, so Zirah asks for your password once.").arg(admin[0].name)
        return qsTr("Some of these belong to the system, so Zirah asks for your password once.")
    }
    // A file's name as shown; hidden while a friend looks (read here, so the text follows the switch)
    function nameOf(path) { return Doctor.namesHidden ? Doctor.nameOf(path) : Doctor.nameOf(path) }
    function placeOf(path) {
        let w = Doctor.namesHidden ? Doctor.where(path) : Doctor.where(path)
        if (w === "~") return qsTr("Home folder")
        if (w.startsWith("~/")) w = w.slice(2)
        return w.split("/").join(" › ")
    }
    function go() {
        const keys = picked.map(r => r.key)
        if (keys.length === 0) return
        if (forGood.length > 0 && typeof confirmDialog !== "undefined") {
            confirmDialog.ask(forGood.length === 1 ? qsTr("Remove it for good?") : qsTr("Remove these for good?"),
                              qsTr("They don’t wait in the Doctor’s log and don’t go to the Trash: once gone, they can’t be put back."),
                              qsTr("Remove for good"),
                              () => { sheet.close(); sheet.chosen(keys) },
                              { lines: forGood.map(r => ({ bold: r.name, text: r.size })) })
            return
        }
        close()
        chosen(keys)
    }

    // ---- where removed things go: a pill (also on the Space page: ReviewSheet.WhereTag) ----
    component WhereTag: Rectangle {
        id: tag
        property string where: ""
        readonly property var spec: ({
            gone: { tone: "info", icon: "refresh", text: qsTr("Fetched again") },
            held: { tone: "ok", icon: "undo", text: qsTr("Doctor’s log · 30 days") },
            trash: { tone: "ok", icon: "trash", text: qsTr("Trash") },
            good: { tone: "bad", icon: "warn", text: qsTr("For good") },
            opens: { tone: "none", icon: "arrow", text: qsTr("You choose") }
        })[where] || null
        readonly property var tn: DoctorLook.tone(spec ? spec.tone : "none")
        visible: spec !== null
        width: tagRow.implicitWidth + 16
        height: 22
        radius: DoctorLook.pillR
        color: tn.soft
        border.width: DoctorLook.mono || DoctorLook.classic ? 1 : 0
        border.color: DoctorLook.mono ? DoctorLook.ink : tn.line
        Accessible.role: Accessible.StaticText
        Accessible.name: spec ? spec.text : ""
        Row {
            id: tagRow
            anchors.centerIn: parent
            spacing: 4
            PathIcon {
                anchors.verticalCenter: parent.verticalCenter
                size: 12
                lineWidth: 2.4
                color: tag.tn.ink
                path: tag.spec ? DoctorLook.icons[tag.spec.icon] : ""
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: tag.spec ? tag.spec.text : ""
                color: tag.tn.ink
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(11.5)
                font.weight: Font.DemiBold
            }
        }
    }

    // Hatching: what could go, or goes later (a stripe every 6 pixels); also on the Space and Temporary files pages
    component Hatch: Item {
        clip: true
        Repeater {
            model: Math.ceil((parent.width + parent.height) / 6) + 1
            delegate: Rectangle {
                required property int index
                x: index * 6        // each leans left as it goes down, so they start from the left edge to past the right
                y: -2
                width: 2
                height: parent.height * 1.6
                rotation: 45
                transformOrigin: Item.TopLeft
                color: DoctorLook.hatch
            }
        }
    }

    component TextLink: Text {
        signal activated
        color: DoctorLook.accent
        font.family: Theme.t.font
        font.pixelSize: Theme.fs(12.5)
        font.weight: Font.DemiBold
        font.underline: linkMouse.containsMouse || activeFocus
        Accessible.role: Accessible.Link
        Accessible.name: text
        activeFocusOnTab: true
        Keys.onReturnPressed: activated()
        Keys.onSpacePressed: activated()
        MouseArea {
            id: linkMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: parent.activated()
        }
    }

    // A column heading of the table
    component Heading: Text {
        color: DoctorLook.muted
        font.family: Theme.t.font
        font.pixelSize: Theme.fs(11.5)
        font.weight: Font.Bold
        font.letterSpacing: 0.5
        font.capitalization: Font.AllUppercase
        elide: Text.ElideRight
    }

    // ---- the doctor, and what this list is ----
    Row {
        width: parent.width
        spacing: 14
        Item {
            width: 76
            height: 76
            Rectangle {
                anchors.fill: parent
                anchors.margins: 6
                radius: DoctorLook.square ? 0 : width / 2
                color: DoctorLook.hues.doc.soft
                border.width: 1
                border.color: DoctorLook.hues.doc.line
            }
            ProfessorCorner {
                size: 76
                move: "talking"
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 90
            text: sheet.intro
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(13)
            lineHeight: 1.15
        }
    }

    // ---- the table ----
    Column {
        width: parent.width
        Item {
            visible: sheet.roomy
            width: parent.width
            height: visible ? 22 : 0
            Heading { x: 34; width: parent.width - 34 - 70 - 170 - 150 - 30; text: qsTr("What") }
            Heading { x: parent.width - 150 - 170 - 70 - 20; width: 70; horizontalAlignment: Text.AlignRight; text: qsTr("Size") }
            Heading { x: parent.width - 150 - 170 - 10; width: 170; text: qsTr("Where it goes") }
            Heading { x: parent.width - 150; width: 150; text: qsTr("Getting it back") }
        }
        Repeater {
            model: sheet.rows
            delegate: Item {
                id: line
                required property var modelData
                readonly property bool on: sheet.ticks[modelData.key] === true
                readonly property var files: modelData.files && modelData.files.length > 0 ? modelData.files : (modelData.path ? [modelData.path] : [])
                readonly property string shownName: modelData.path ? sheet.nameOf(modelData.path) : modelData.name
                width: parent.width
                height: lineBody.height + 18
                Accessible.role: Accessible.ListItem
                Accessible.name: shownName + ", " + modelData.size
                Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
                Item {
                    id: lineBody
                    x: 4
                    y: 9
                    width: parent.width - 8
                    height: Math.max(28, what.height)
                    DocCheck {
                        anchors.verticalCenter: sheet.roomy ? parent.verticalCenter : undefined
                        y: sheet.roomy ? 0 : 5
                        checked: line.on
                        name: line.shownName
                        onToggled: (on) => sheet.tick(line.modelData.key, on)
                    }
                    AreaIcon {
                        x: 34
                        y: sheet.roomy ? (parent.height - height) / 2 : 0
                        size: 28
                        area: line.modelData.area
                        icon: DoctorLook.icons[line.modelData.icon] || ""
                    }
                    Column {
                        id: what
                        x: 72
                        width: (sheet.roomy ? parent.width - 70 - 170 - 150 - 30 : parent.width - 80 - 10) - 72
                        spacing: 2
                        Row {
                            spacing: 6
                            width: parent.width
                            Text {
                                width: Math.min(implicitWidth, parent.width - (lockMark.visible ? 20 : 0))
                                text: line.shownName
                                elide: Text.ElideMiddle
                                color: DoctorLook.text
                                font.family: Theme.t.font
                                font.pixelSize: Theme.fs(13)
                                font.weight: Font.DemiBold
                            }
                            PathIcon {
                                id: lockMark
                                visible: line.modelData.admin === true
                                anchors.verticalCenter: parent.verticalCenter
                                size: 13
                                lineWidth: 2
                                color: DoctorLook.muted
                                path: DoctorLook.icons.lock
                                Accessible.role: Accessible.Graphic
                                Accessible.name: qsTr("Asks for your password")
                                HoverHandler { id: lockHover }
                                HoverTip { target: lockMark; hovered: lockHover.hovered; text: qsTr("Asks for your password") }
                            }
                        }
                        Text {
                            visible: text !== ""
                            width: parent.width
                            text: line.modelData.detail || ""
                            wrapMode: Text.Wrap
                            color: DoctorLook.muted
                            font.family: Theme.t.font
                            font.pixelSize: Theme.fs(11.5)
                            lineHeight: 1.1
                        }
                        // Narrow: where it goes and how it comes back, under the words
                        Column {
                            visible: !sheet.roomy
                            width: parent.width
                            spacing: 3
                            topPadding: 3
                            WhereTag { where: line.modelData.where }
                            Text {
                                width: parent.width
                                text: line.modelData.back || ""
                                wrapMode: Text.Wrap
                                color: DoctorLook.muted
                                font.family: Theme.t.font
                                font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        // Every file, when asked
                        Column {
                            visible: sheet.everyFile && line.files.length > 0
                            width: parent.width
                            topPadding: 4
                            spacing: 1
                            Repeater {
                                model: sheet.everyFile ? line.files.slice(0, 40) : []
                                delegate: Text {
                                    required property var modelData
                                    width: parent.width
                                    text: sheet.placeOf(modelData)
                                    elide: Text.ElideMiddle
                                    color: DoctorLook.muted
                                    font.family: Theme.t.font
                                    font.pixelSize: Theme.fs(11.5)
                                }
                            }
                            Text {
                                visible: line.files.length > 40
                                text: line.files.length - 40 === 1 ? qsTr("and 1 more") : qsTr("and %n more", "", line.files.length - 40)
                                color: DoctorLook.muted
                                font.family: Theme.t.font
                                font.pixelSize: Theme.fs(11.5)
                                font.italic: true
                            }
                        }
                    }
                    Text {
                        x: sheet.roomy ? parent.width - 150 - 170 - 70 - 20 : parent.width - 80
                        y: sheet.roomy ? (parent.height - height) / 2 : 0
                        width: sheet.roomy ? 70 : 80
                        horizontalAlignment: Text.AlignRight
                        text: line.modelData.size || ""
                        color: DoctorLook.text
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(13)
                        font.weight: Font.Bold
                    }
                    WhereTag {
                        visible: sheet.roomy && spec !== null
                        x: parent.width - 150 - 170 - 10
                        y: (parent.height - height) / 2
                        where: line.modelData.where
                    }
                    Text {
                        visible: sheet.roomy
                        x: parent.width - 150
                        y: (parent.height - height) / 2
                        width: 150
                        text: line.modelData.back || ""
                        wrapMode: Text.Wrap
                        color: DoctorLook.muted
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(12)
                        lineHeight: 1.1
                    }
                }
            }
        }
    }

    // ---- what it frees, and when ----
    DocCard {
        padding: 14
        spacing: 7
        Text {
            width: parent.width
            text: sheet.summary()
            textFormat: Text.StyledText
            wrapMode: Text.Wrap
            color: DoctorLook.text
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(14)
        }
        // Now, later (the log), and when the Trash is emptied
        Row {
            id: freesBar
            visible: sheet.count > 0
            width: parent.width
            height: 8
            spacing: 3
            readonly property real whole: Math.max(1, sheet.nowBytes + sheet.heldBytes + sheet.trashBytes)
            readonly property real room: width - 6
            Rectangle {
                visible: sheet.nowBytes > 0
                width: freesBar.room * sheet.nowBytes / freesBar.whole
                height: 8
                radius: DoctorLook.square ? 0 : 3
                color: DoctorLook.tone("ok").fill
            }
            Rectangle {
                visible: sheet.heldBytes > 0
                width: freesBar.room * sheet.heldBytes / freesBar.whole
                height: 8
                radius: DoctorLook.square ? 0 : 3
                color: "transparent"
                border.width: 1
                border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
                Hatch { anchors.fill: parent; anchors.margins: 1 }
            }
            Rectangle {
                visible: sheet.trashBytes > 0
                width: freesBar.room * sheet.trashBytes / freesBar.whole
                height: 8
                radius: DoctorLook.square ? 0 : 3
                color: DoctorLook.track
                border.width: 1
                border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
            }
        }
        Row {
            visible: sheet.admin.length > 0
            width: parent.width
            spacing: 6
            PathIcon {
                anchors.verticalCenter: parent.verticalCenter
                size: 13
                lineWidth: 2
                color: DoctorLook.muted
                path: DoctorLook.icons.lock
            }
            Text {
                width: parent.width - 19
                text: sheet.adminWords()
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(12)
            }
        }
    }

    footer: [
        TextLink {
            visible: sheet.anyFiles
            text: sheet.everyFile ? qsTr("Hide the files") : qsTr("Show every file…")
            onActivated: sheet.everyFile = !sheet.everyFile
        }
    ]
    buttons: [
        PushButton {
            text: qsTr("Cancel")
            onClicked: sheet.close()
        },
        PushButton {
            primary: true
            enabled: sheet.count > 0
            icon: sheet.admin.length > 0 ? DoctorLook.icons.lock : sheet.allTrash ? DoctorLook.icons.trash : ""
            text: sheet.count === 0 ? qsTr("Nothing ticked")
                : sheet.allTrash ? (sheet.count === 1 ? qsTr("Move 1 to the Trash") : qsTr("Move %n to the Trash", "", sheet.count))
                : sheet.count === 1 ? qsTr("Remove 1 thing") : qsTr("Remove %n things", "", sheet.count)
            onClicked: sheet.go()
        }
    ]
}
