import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Lockers

// Terminal commands: what you type in Zirah Terminal and which Linux box
// answers (one command in a picture, then a table where a click on another
// box changes it), and the folders boxes have been in. commands.cpp.
Item {
    id: page
    readonly property bool folders: win.tab === "folders"
    // View › Show Commands (and the switch beside "Find a command")
    function showOnly(v) { findField.text = ""; BoxCommands.find = ""; BoxCommands.show = v }
    readonly property var boxes: BoxCommands.boxes
    readonly property color teal: "#0F766E"
    readonly property color blue: "#2563EB"
    Component.onCompleted: BoxCommands.refresh()
    Component.onDestruction: BoxCommands.find = ""

    // A column for Zirah and one for each box; with many boxes, only tiles
    readonly property int cols: boxes.length + 1
    readonly property real tableW: width - 36
    readonly property real nameW: Math.max(170, Math.min(300, tableW - cols * 132 - 28))
    readonly property real colW: Math.min(190, (tableW - 28 - nameW - cols * 8) / cols)
    readonly property bool tight: colW < 96

    PageHeader {
        id: head
        x: 18; y: 14; width: parent.width - 36
        title: qsTr("Terminal commands")
        sub: qsTr("What you type in Zirah Terminal, and which box answers")
        PushButton { text: qsTr("Open Terminal"); readonly property string command: "openTerminalApp"; onClicked: win.run(command) }
    }

    Item {
        id: tabs
        anchors.top: head.bottom; anchors.topMargin: 10
        x: 18; width: parent.width - 36; height: 32
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
        Row {
            height: parent.height
            spacing: 4
            Repeater {
                model: [["overview", qsTr("Commands")], ["folders", qsTr("Folders")]]
                delegate: Item {
                    required property var modelData
                    readonly property bool on: (modelData[0] === "folders") === page.folders
                    width: tabText.implicitWidth + 24; height: parent.height
                    Text {
                        id: tabText
                        anchors.centerIn: parent
                        text: modelData[1]
                        color: parent.on ? Theme.c.text : Theme.c.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: parent.on ? Font.DemiBold : Font.Normal
                    }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: parent.on ? Look.accent : "transparent" }
                    readonly property string command: modelData[0] === "folders" ? "tabFolders" : "tabCommands"
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run(parent.command) }
                    Accessible.role: Accessible.PageTab; Accessible.name: modelData[1]
                }
            }
        }
    }

    // ---------------------------------------------------- no box yet
    Column {
        visible: page.boxes.length === 0
        anchors.centerIn: parent
        width: Math.min(440, parent.width - 60)
        spacing: 12
        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; path: Look.icons.term; size: 40; lineWidth: 1.6; color: Theme.c.muted }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            text: BoxCommands.reading ? qsTr("Looking through your boxes…")
                : Lockers.totals.boxes > 0 ? qsTr("Your boxes haven’t been looked through yet. Start one, and its commands work in Zirah Terminal.")
                : qsTr("Make a Linux box, and every command in it works in Zirah Terminal: type gcc, and the box that has it answers.")
            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); lineHeight: 1.25
        }
        PushButton {
            visible: !(Lockers.totals.boxes > 0)
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("New Linux box"); primary: true
            readonly property string command: "newBox"
            onClicked: win.run(command)
        }
    }

    // ---------------------------------------------------- commands
    Item {
        id: commandsBody
        visible: page.boxes.length > 0 && !page.folders
        anchors.top: tabs.bottom; anchors.topMargin: 12
        x: 18; width: parent.width - 36
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16

        // The picture: what is typed, and who answers
        Rectangle {
            id: hero
            readonly property var deep: Look.deepOf(page.teal)
            readonly property var ex: BoxCommands.example
            // The one that answers in the middle, up to two others around it
            readonly property var doors: {
                const who = ex.who || [], on = who.find(w => w.on), rest = who.filter(w => !w.on)
                rest.sort((a, b) => (b.has ? 1 : 0) - (a.has ? 1 : 0))
                if (!on) return rest.slice(0, 3).map((w, i) => Object.assign({ at: rest.length < 2 ? 89 : rest.length < 3 ? 60 + 58 * i : 35 + 54 * i }, w))
                const out = [Object.assign({ at: 89 }, on)]
                if (rest[0]) out.push(Object.assign({ at: rest.length > 1 && rest[0].box !== "" ? 143 : 35 }, rest[0]))
                if (rest[1]) out.push(Object.assign({ at: out[1].at === 35 ? 143 : 35 }, rest[1]))
                return out
            }
            readonly property real doorX: width - 238
            readonly property real keyX: Math.max(226, Math.round((doorX - 122) / 2 + 34))
            width: parent.width; height: 178
            radius: Look.heroR
            border.width: deep.border === "transparent" ? 0 : 1; border.color: deep.border
            gradient: Gradient { orientation: Gradient.Horizontal; GradientStop { position: 0; color: hero.deep.a } GradientStop { position: 1; color: hero.deep.b } }
            clip: true

            Column {
                x: 18; y: 20; width: hero.keyX - 18 - 22
                spacing: 6
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Type it, and the right box answers"); color: hero.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold; lineHeight: 1.05 }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: (page.boxes.length === 1 ? qsTr("%1 commands in your box work in Zirah Terminal.").arg(BoxCommands.total.toLocaleString(Qt.locale(), "f", 0))
                                                   : qsTr("%1 commands in your %2 boxes work in Zirah Terminal.").arg(BoxCommands.total.toLocaleString(Qt.locale(), "f", 0)).arg(page.boxes.length))
                        + (BoxCommands.chosen === 1 ? " " + qsTr("For one of them you have chosen a box.") : BoxCommands.chosen > 1 ? " " + qsTr("For %1 of them you have chosen a box.").arg(BoxCommands.chosen) : "")
                    color: hero.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
                }
            }
            Repeater {
                model: hero.doors
                delegate: Shape {
                    id: way
                    required property var modelData
                    readonly property real x0: hero.keyX + 124
                    readonly property real x1: hero.doorX - 6
                    anchors.fill: parent
                    opacity: modelData.on ? 1 : 0.5
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: hero.deep.text; fillColor: "transparent"
                        strokeWidth: way.modelData.on ? 3.5 : 2
                        strokeStyle: way.modelData.on ? ShapePath.SolidLine : ShapePath.DashLine
                        dashPattern: [2, 3]
                        capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        startX: way.x0; startY: 89
                        PathCubic {
                            x: way.x1 - (way.modelData.on ? 2 : 0); y: way.modelData.at
                            control1X: way.x0 + (way.x1 - way.x0) * 0.45; control1Y: 89
                            control2X: way.x1 - (way.x1 - way.x0) * 0.5; control2Y: way.modelData.at
                        }
                    }
                    ShapePath {
                        strokeColor: way.modelData.on ? hero.deep.text : "transparent"; fillColor: "transparent"
                        strokeWidth: 3.5; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        startX: way.x1 - 12; startY: way.modelData.at - 8
                        PathLine { x: way.x1 - 2; y: way.modelData.at }
                        PathLine { x: way.x1 - 12; y: way.modelData.at + 8 }
                    }
                }
            }
            Rectangle {
                x: hero.keyX; y: 63
                width: 122; height: 52; radius: Look.ir
                color: Look.mono ? Look.paper : Look.dark || Look.classic ? Qt.rgba(0, 0, 0, 0.38) : Qt.rgba(1, 1, 1, 0.96)
                readonly property color ink: Look.mono ? Look.ink : Look.dark || Look.classic ? "#FFFFFF" : "#0F172A"
                border.width: 1; border.color: Look.mono ? Look.ink : Qt.rgba(1, 1, 1, 0.35)
                Row {
                    property bool upright: true   // a terminal reads from the left in every language
                    anchors.centerIn: parent
                    Text { text: "❯ "; color: Look.mono ? parent.parent.ink : Look.dark || Look.classic ? "#5EEAD4" : page.teal; font.family: Theme.t.monoFont; font.pixelSize: 18; font.weight: Font.DemiBold }
                    Text { text: hero.ex.key || ""; width: Math.min(implicitWidth, 84); elide: Text.ElideRight; color: parent.parent.ink; font.family: Theme.t.monoFont; font.pixelSize: 18; font.weight: Font.DemiBold }
                }
            }
            Repeater {
                model: hero.doors
                delegate: Rectangle {
                    id: door
                    required property var modelData
                    readonly property bool on: modelData.on
                    readonly property string called: modelData.box === "" ? qsTr("Zirah") : modelData.box
                    x: hero.doorX; y: modelData.at - 23
                    width: 220; height: 46; radius: Look.ir
                    color: on ? (Look.mono ? Look.paper : Look.dark ? Qt.rgba(1, 1, 1, 0.94) : "#FFFFFF") : (Look.mono ? Look.ink : Qt.rgba(1, 1, 1, 0.12))
                    border.width: 1; border.color: Look.mono ? Look.paper : Qt.rgba(1, 1, 1, on ? 0.9 : 0.3)
                    readonly property color ink: on ? (Look.mono ? Look.ink : "#0F172A") : hero.deep.text
                    WhoTile { id: doorTile; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 24; box: door.modelData.box }
                    Column {
                        x: 46; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 46 - (door.on ? 34 : 10)
                        Text { width: parent.width; elide: Text.ElideRight; text: door.called; color: door.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            readonly property string version: door.modelData.text ? hero.ex.key + " " + door.modelData.text : ""
                            text: !door.modelData.has ? qsTr("Doesn’t have it")
                                : door.on ? (version ? qsTr("Answers, with %1").arg(version) : qsTr("Answers"))
                                : (version ? qsTr("Has it too, %1").arg(version) : qsTr("Has it too"))
                            color: door.ink; opacity: 0.8; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    PathIcon { property bool upright: true; visible: door.on; anchors.right: parent.right; anchors.rightMargin: 11; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.ok; size: 17; lineWidth: 2.8; color: Look.mono ? Look.ink : "#15803D" }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: door.called
                }
            }
        }

        // Find, and which to show
        Item {
            id: tools
            anchors.top: hero.bottom; anchors.topMargin: 12
            width: parent.width; height: 30
            Field {
                id: findField
                width: 230; height: 30
                placeholder: qsTr("Find a command")
                onEdited: findSoon.restart()
                onAccepted: { findSoon.stop(); BoxCommands.find = text }
                Timer { id: findSoon; interval: 150; onTriggered: BoxCommands.find = findField.text }
            }
            Segmented {
                id: seg
                anchors.left: findField.right; anchors.leftMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                opacity: BoxCommands.find === "" ? 1 : 0.55
                options: (page.boxes.length > 1 ? [{ label: qsTr("Often used"), value: "often" }, { label: qsTr("In more than one"), value: "two" }] : [{ label: qsTr("Often used"), value: "often" }])
                    .concat([{ label: qsTr("All %1").arg(BoxCommands.total.toLocaleString(Qt.locale(), "f", 0)), value: "all" }])
                current: BoxCommands.show
                onPicked: (v) => win.run("show:" + v)
            }
            Text {
                anchors.left: seg.right; anchors.leftMargin: 12; anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
                text: qsTr("Click another box to change who answers")
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }

        Rectangle {
            anchors.top: tools.bottom; anchors.topMargin: 12
            anchors.bottom: parent.bottom
            width: parent.width
            radius: Look.ir + 2
            color: Look.card
            border.width: 1; border.color: Look.cardBorder
            clip: true

            Item {
                id: tableHead
                width: parent.width; height: 30
                Text { x: 14; width: page.nameW; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: qsTr("What you type"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                Row {
                    x: 14 + page.nameW + 8; height: parent.height
                    spacing: 8
                    Repeater {
                        model: [""].concat(page.boxes.map(b => b.name))
                        delegate: Text {
                            required property string modelData
                            width: page.colW; leftPadding: page.tight ? 0 : 8; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter
                            text: modelData === "" ? qsTr("Zirah") : modelData
                            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                        }
                    }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
            }
            ListView {
                id: list
                anchors.top: tableHead.bottom; anchors.bottom: parent.bottom; anchors.bottomMargin: 1
                width: parent.width
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: BoxCommands.rows
                reuseItems: true
                delegate: Item {
                    id: row
                    required property string key
                    required property string what
                    required property string note
                    required property var who
                    width: list.width; height: 51
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
                    Column {
                        x: 14; width: page.nameW; anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideRight; text: row.key; color: Theme.c.text; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; visible: text !== ""; text: [row.what, row.note].filter(x => x !== "").join(" · "); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Row {
                        x: 14 + page.nameW + 8; height: parent.height
                        spacing: 8
                        Repeater {
                            model: row.who
                            delegate: Rectangle {
                                id: chip
                                required property var modelData
                                readonly property bool on: modelData.on
                                readonly property bool has: modelData.has
                                readonly property string called: modelData.box === "" ? qsTr("Zirah") : modelData.box
                                anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                                width: page.tight ? Math.min(page.colW, 62) : page.colW; height: 32
                                radius: Look.square ? 0 : 16
                                color: on ? (Look.mono ? Look.ink : Look.tone("ok").soft) : chipMouse.containsMouse && has ? Theme.c.hover : "transparent"
                                border.width: has ? (on && !Look.mono ? 1.5 : 1) : 0
                                border.color: on ? (Look.mono ? Look.ink : Look.tone("ok").fill) : Look.cardBorder
                                opacity: has ? 1 : 0.5
                                readonly property color ink: on && Look.mono ? Look.paper : Theme.c.text
                                WhoTile { id: chipTile; visible: chip.has; x: 8; anchors.verticalCenter: parent.verticalCenter; box: chip.modelData.box }
                                Text {
                                    anchors.left: parent.left; anchors.leftMargin: chip.has ? 33 : 10
                                    anchors.right: tick.visible ? tick.left : parent.right; anchors.rightMargin: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    visible: !page.tight || !chip.has
                                    elide: Text.ElideRight
                                    text: !chip.has ? (page.tight ? "–" : qsTr("not there")) : chip.modelData.text || (chip.on ? qsTr("answers") : qsTr("has it"))
                                    color: chip.has ? chip.ink : Theme.c.muted
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: chip.on ? Font.DemiBold : Font.Normal
                                }
                                PathIcon { property bool upright: true; id: tick; visible: chip.on; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.ok; size: 13; lineWidth: 3; color: Look.mono ? Look.paper : Look.tone("ok").ink }
                                MouseArea {
                                    id: chipMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: chip.has && !chip.on
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: chip.pick()
                                }
                                // Zirah has it too: what changes is worth a look first
                                function pick() {
                                    if (row.who[0].has) win.askWho(row.key)
                                    else BoxCommands.choose(row.key, chip.modelData.box)
                                }
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: chip.has ? qsTr("%1 answers %2").arg(chip.called).arg(row.key) : qsTr("%1 doesn’t have %2").arg(chip.called).arg(row.key)
                                Accessible.checked: chip.on
                                Accessible.onPressAction: if (chip.has && !chip.on) chip.pick()
                            }
                        }
                    }
                }
                Text {
                    visible: list.count === 0
                    x: 14; y: 14; width: parent.width - 28; wrapMode: Text.Wrap
                    text: BoxCommands.find !== "" ? qsTr("No box has a command with “%1” in its name.").arg(BoxCommands.find) : qsTr("Nothing here yet. “All” has every command in your boxes.")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            ScrollBar { flickable: list; anchors.right: list.right; anchors.top: list.top; anchors.bottom: list.bottom; width: 10 }
        }
    }

    // ---------------------------------------------------- folders
    Flickable {
        id: folderFlick
        visible: page.boxes.length > 0 && page.folders
        anchors.top: tabs.bottom; anchors.topMargin: 12
        x: 18; width: parent.width - 36
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        contentHeight: folderCol.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: folderCol
            width: parent.width
            spacing: 12

            Rectangle {
                id: map
                readonly property var look: Look.heroOf(page.blue)
                // The folders last used, then some of the home's own, which stay shut
                readonly property var open: BoxCommands.folders.slice(0, Math.max(2, Math.min(5, Math.floor(width / 102) - 3)))
                readonly property var shut: [qsTr("Documents"), qsTr("Pictures"), qsTr("Mail"), qsTr("Keys")]
                readonly property var items: open.map(f => ({ name: f.name, box: f.box || f.last, hue: f.hue })).concat(shut.map((n, i) => ({ name: n, box: "", hue: "", icon: i === 3 ? "lock" : "folder" }))).slice(0, Math.max(3, Math.floor((width - 24) / 102)))
                readonly property real step: Math.min(132, (width - 24) / Math.max(1, items.length))
                readonly property real x0: (width - step * items.length) / 2
                readonly property var shown: page.boxes.filter(b => items.some(i => i.box === b.name))
                function folderX(i) { return x0 + step * i + step / 2 }
                // Each box over the middle of its folders, and not over another one
                readonly property var boxXs: {
                    const out = []
                    for (const b of shown) {
                        const xs = items.map((it, i) => it.box === b.name ? folderX(i) : -1).filter(x => x >= 0)
                        out.push(xs.reduce((a, x) => a + x, 0) / xs.length)
                    }
                    const order = out.map((x, i) => i).sort((a, b) => out[a] - out[b])
                    for (let k = 1; k < order.length; ++k) out[order[k]] = Math.max(out[order[k]], out[order[k - 1]] + 158)
                    return out
                }
                width: parent.width; height: 196
                radius: Look.heroR
                border.width: 1; border.color: look.border
                gradient: Gradient { GradientStop { position: 0; color: map.look.a } GradientStop { position: 1; color: map.look.b } }
                clip: true
                Text { x: 16; y: 12; width: parent.width - 32; elide: Text.ElideRight; text: qsTr("Your home folder, and what a box may open in it"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Repeater {
                    model: map.items
                    delegate: Item {
                        id: spot
                        required property var modelData
                        required property int index
                        readonly property int who: map.shown.findIndex(b => b.name === modelData.box)
                        readonly property color line: Look.mono ? Look.ink : Look.mix(modelData.hue || "#64748B", "#FFFFFF", Look.dark ? 0.25 : 0)
                        anchors.fill: parent
                        Shape {
                            visible: spot.who >= 0
                            anchors.fill: parent
                            preferredRendererType: Shape.CurveRenderer
                            ShapePath {
                                strokeColor: spot.line; strokeWidth: 2.4; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                                startX: spot.who >= 0 ? map.boxXs[spot.who] : 0; startY: 77
                                PathCubic {
                                    x: map.folderX(spot.index); y: 114
                                    control1X: spot.who >= 0 ? map.boxXs[spot.who] : 0; control1Y: 97
                                    control2X: map.folderX(spot.index); control2Y: 94
                                }
                            }
                        }
                        Column {
                            x: map.folderX(spot.index) - width / 2; y: 112
                            width: map.step - 8
                            spacing: 2
                            Shape {
                                id: pic
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 42; height: 42
                                preferredRendererType: Shape.CurveRenderer
                                ShapePath {
                                    scale: Qt.size(42 / 24, 42 / 24)
                                    strokeWidth: 1.5 * 24 / 42 * 1.6
                                    strokeColor: spot.who >= 0 ? spot.line : Theme.c.muted
                                    strokeStyle: spot.who >= 0 ? ShapePath.SolidLine : ShapePath.DashLine
                                    dashPattern: [2, 2]
                                    joinStyle: ShapePath.RoundJoin; capStyle: ShapePath.RoundCap
                                    fillColor: spot.who < 0 ? "transparent" : Look.mono ? Look.ink : Qt.rgba(spot.line.r, spot.line.g, spot.line.b, Look.dark ? 0.35 : 0.22)
                                    PathSvg { path: Look.icons[spot.modelData.icon || "folder"] }
                                }
                            }
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideMiddle; text: spot.modelData.name; color: spot.who >= 0 ? Theme.c.text : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: spot.who >= 0 ? Font.DemiBold : Font.Normal }
                        }
                    }
                }
                Repeater {
                    model: map.shown
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        x: Math.round(Math.max(12, Math.min(map.width - width - 12, map.boxXs[index] - width / 2))); y: 42
                        width: Math.ceil(Math.min(chipRow.implicitWidth + 22, 150)); height: 34
                        radius: Look.ir
                        color: Look.cardSolid
                        border.width: 1; border.color: Look.cardBorder
                        clip: true
                        Row {
                            id: chipRow
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            WhoTile { anchors.verticalCenter: parent.verticalCenter; size: 20; box: modelData.name }
                            Text { anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, 108); elide: Text.ElideRight; text: modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        }
                    }
                }
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("Your home folder, and what a box may open in it")
            }

            Rectangle {
                width: parent.width; height: Math.max(58, rowsCol.implicitHeight)
                radius: Look.ir + 2
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                clip: true
                Text {
                    visible: BoxCommands.folders.length === 0
                    x: 14; width: parent.width - 28; height: parent.height
                    verticalAlignment: Text.AlignVCenter; wrapMode: Text.Wrap
                    text: qsTr("No box has been in your folders yet. Type one of its commands in a folder in Zirah Terminal, and the folder is listed here.")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Column {
                    id: rowsCol
                    width: parent.width
                    Repeater {
                        model: BoxCommands.folders
                        delegate: Item {
                            id: fRow
                            required property var modelData
                            required property int index
                            width: rowsCol.width; height: 58
                            Rectangle { visible: fRow.index > 0; width: parent.width; height: 1; color: Look.line }
                            PathIcon { x: 14; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.folder; size: 22; lineWidth: 1.8; color: Look.mono ? Look.ink : Look.heroOf(page.blue).ink }
                            Column {
                                x: 48; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 48 - 154 - 30 - 34
                                spacing: 1
                                Text { width: parent.width; elide: Text.ElideMiddle; text: fRow.modelData.shown; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: (Say.rightToLeft ? "\u200f" : "") + fRow.modelData.text; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                            Rectangle {
                                id: pickBox
                                anchors.right: forget.left; anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                width: 154; height: 30; radius: Theme.c.fieldRadius
                                color: pickMouse.containsMouse ? Theme.c.hover : Look.cardSolid
                                border.width: 1; border.color: Theme.c.fieldBorder
                                WhoTile { id: pickTile; visible: fRow.modelData.box !== ""; x: 7; anchors.verticalCenter: parent.verticalCenter; box: fRow.modelData.box }
                                Text {
                                    anchors.left: parent.left; anchors.leftMargin: pickTile.visible ? 32 : 11
                                    anchors.right: parent.right; anchors.rightMargin: 24
                                    anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight
                                    text: fRow.modelData.box || qsTr("As usual")
                                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                }
                                PathIcon { anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter; path: "M6 9l6 6 6-6"; size: 12; lineWidth: 2.4; color: Theme.c.text }
                                MouseArea { id: pickMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pickBox.choose() }
                                function choose() {
                                    win.popMenu(pickBox, page.boxes.map(b => ({ id: "box:" + b.name, label: b.name })).concat([{ separator: true }, { id: "usual", label: qsTr("As usual") }]),
                                                (id) => BoxCommands.setFolderBox(fRow.modelData.path, id === "usual" ? "" : id.slice(4)))
                                }
                                Accessible.role: Accessible.ComboBox
                                Accessible.name: qsTr("Which box answers in %1").arg(fRow.modelData.shown)
                                Accessible.onPressAction: pickBox.choose()
                            }
                            IconButton {
                                id: forget
                                anchors.right: parent.right; anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                icon: "x"; label: qsTr("Forget this folder")
                                onClicked: win.run("forgetFolder:" + fRow.index)
                            }
                        }
                    }
                }
            }

            Row {
                width: parent.width
                spacing: 12
                Repeater {
                    model: [
                        { icon: "clock", tone: "ok", title: qsTr("Open only while a command runs"), text: qsTr("When gcc ends, the folder is shut again. A command that keeps running keeps its folder.") },
                        { icon: "lock", tone: "none", title: qsTr("Never, for any box"), text: qsTr("Your whole home folder, hidden folders like .ssh, and where Passwords, Mail and Backup keep things.") }
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        width: (folderCol.width - 12) / 2; height: Math.max(74, noteCol.implicitHeight + 24)
                        radius: Look.ir
                        color: Look.tone(modelData.tone).soft
                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        PathIcon { x: 14; y: 14; path: Look.icons[modelData.icon]; size: 18; lineWidth: 2.1; color: Look.tone(modelData.tone).ink }
                        Column {
                            id: noteCol
                            x: 42; y: 12; width: parent.width - 42 - 14
                            spacing: 2
                            Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.title; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15 }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { visible: folderFlick.visible && needed; flickable: folderFlick; anchors.left: folderFlick.right; anchors.leftMargin: 3; anchors.top: folderFlick.top; anchors.bottom: folderFlick.bottom; width: 10 }
}
