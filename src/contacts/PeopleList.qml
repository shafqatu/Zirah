import QtQuick
import Zirah.Ui
import Zirah.Contacts

// The middle list: the people of the chosen book or group, under their
// letters, each with a face, a line of who they are, and a mark for a
// birthday today or a certificate Mail can encrypt with.
Item {
    id: list
    property var people: []
    property string title: ""
    property int total: 0
    property string selected: ""
    property string searching: ""
    property int version: 0
    signal chosen(string uid)
    signal importAsked()
    signal exportAsked()
    property var commands: null        // the window's CommandList (the icons' tips)
    readonly property var t: Theme.t

    // Letters as rows of their own (the birthdays list goes by date instead)
    readonly property var rows: {
        const out = []
        let letter = ""
        const byDate = people.length > 0 && people[0].birthdayIn !== undefined && title === qsTr("Birthdays this month")
        for (const p of people) {
            const l = byDate ? "" : (p.letter || "#")
            if (l !== letter) { letter = l; out.push({ heading: l }) }
            out.push(p)
        }
        return out
    }
    function subOf(p) {
        if (p.birthdayIn === 0) return qsTr("Birthday today")
        const bits = []
        if (p.note === "Me") bits.push(qsTr("Me"))
        if (p.org) bits.push(p.org)
        if (p.linked) bits.push(Look.plural(p.linked + 1, qsTr("1 card"), qsTr("%1 cards")))
        if (bits.length === 0) bits.push(p.email || p.phone || p.bookName || "")
        return bits.join(" · ")
    }
    function moveBy(step) {
        const ppl = people
        if (!ppl.length) return
        let i = ppl.findIndex(p => p.uid === selected)
        i = Math.max(0, Math.min(ppl.length - 1, i < 0 ? 0 : i + step))
        chosen(ppl[i].uid)
        for (let r = 0; r < rows.length; ++r) if (rows[r].uid === ppl[i].uid) { view.positionViewAtIndex(r, ListView.Contain); break }
    }

    Item {
        id: head
        width: parent.width; height: 40
        Row {
            x: 14; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Text {
                text: list.title
                width: Math.min(implicitWidth, head.width - 120)
                elide: Text.ElideRight
                color: Theme.c.text; font.family: list.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                anchors.baseline: countText.baseline
            }
            Text {
                id: countText
                text: String(list.total)
                color: Theme.c.muted; font.family: list.t.font; font.pixelSize: Theme.fs(11.5)
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Repeater {
                model: [{ icon: "imp", tip: qsTr("Import people from a file…"), act: "import" }, { icon: "exp", tip: qsTr("Export…"), act: "export" }]
                delegate: Rectangle {
                    id: actButton
                    required property var modelData
                    readonly property string command: modelData.act
                    width: 26; height: 26
                    radius: Look.rowR
                    color: hm.containsMouse ? Theme.c.hover : "transparent"
                    PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; path: Look.icons[modelData.icon]; color: Theme.c.muted }
                    MouseArea { id: hm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: modelData.act === "import" ? list.importAsked() : list.exportAsked() }
                    HoverTip { target: actButton; hovered: hm.containsMouse; commands: list.commands; command: actButton.command; text: actButton.modelData.tip }
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.tip
                }
            }
        }
    }

    ListView {
        id: view
        anchors.top: head.bottom; anchors.bottom: parent.bottom
        anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: 8; anchors.rightMargin: 8; anchors.bottomMargin: 6
        clip: true
        model: list.rows
        boundsBehavior: Flickable.StopAtBounds
        Accessible.role: Accessible.List
        Accessible.name: list.title
        delegate: Item {
            id: row
            required property var modelData
            readonly property bool heading: modelData.heading !== undefined
            readonly property bool on: !heading && modelData.uid === list.selected
            width: view.width
            height: heading ? (modelData.heading === "" ? 4 : 22) : 42
            Text {
                visible: row.heading
                x: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: 3
                text: row.modelData.heading || ""
                color: Look.accent; font.family: list.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
            }
            Rectangle {
                visible: !row.heading
                anchors.fill: parent
                anchors.topMargin: 1; anchors.bottomMargin: 1
                radius: Look.rowR
                color: row.on ? Look.selBg : (rm.containsMouse ? Theme.c.hover : "transparent")
                Face {
                    id: rowFace
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    size: 28
                    uid: row.modelData.uid || ""
                    hasPhoto: row.modelData.hasPhoto === true
                    initials: row.modelData.initials || "?"
                    tint: row.modelData.tint || "#64748B"
                    version: list.version
                }
                Column {
                    anchors.left: rowFace.right; anchors.leftMargin: 9
                    anchors.right: mark.left; anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Row {
                        width: parent.width
                        spacing: 4
                        Text {
                            width: Math.min(implicitWidth, parent.width - (favStar.visible ? 16 : 0))
                            elide: Text.ElideRight
                            text: row.modelData.name || ""
                            color: row.on ? Look.selInk : Theme.c.text
                            font.family: list.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                        PathIcon {
                            id: favStar
                            visible: row.modelData.favourite === true
                            anchors.verticalCenter: parent.verticalCenter
                            size: 10; lineWidth: 2; path: Look.icons.star
                            color: row.on && Look.mono ? Look.paper : Look.star
                        }
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: list.subOf(row.modelData)
                        opacity: 0.75
                        color: row.on ? Look.selInk : Theme.c.text
                        font.family: list.t.font; font.pixelSize: Theme.fs(10.5)
                    }
                }
                PathIcon {
                    id: mark
                    readonly property string kind: row.modelData.birthdayIn === 0 ? "cake" : (row.modelData.encrypted ? "lock" : "")
                    visible: kind !== ""
                    anchors.right: parent.right; anchors.rightMargin: 9
                    anchors.verticalCenter: parent.verticalCenter
                    width: kind === "" ? 0 : 13
                    size: 13; lineWidth: 2.2
                    path: kind ? Look.icons[kind] : ""
                    color: row.on && Look.mono ? Look.paper : (kind === "cake" ? Look.cake : Look.tone("ok").ink)
                    Accessible.name: kind === "cake" ? qsTr("Birthday today") : qsTr("Can get encrypted mail")
                    // (the row takes the hover: the pointer over the mark)
                    readonly property bool over: rm.containsMouse && rm.mouseX >= mark.x - 4 && rm.mouseX <= mark.x + mark.width + 4
                    HoverTip { target: mark; hovered: mark.visible && mark.over; text: mark.Accessible.name }
                }
                MouseArea {
                    id: rm
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: list.chosen(row.modelData.uid)
                }
                Accessible.role: Accessible.ListItem
                Accessible.name: (row.modelData.name || "") + ", " + list.subOf(row.modelData)
            }
        }
        ScrollBar { flickable: view; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
    }

    Text {
        anchors.centerIn: view
        width: view.width - 40
        visible: list.people.length === 0
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: list.searching ? qsTr("Nobody matches “%1”.").arg(list.searching) : qsTr("Nobody here yet.")
        color: Theme.c.muted; font.family: list.t.font; font.pixelSize: Theme.fs(12.5)
    }
}
