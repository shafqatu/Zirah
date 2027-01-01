import QtQuick
import Zirah.Ui
import "Items.js" as Items
import "Paint.js" as Paint

// The home grid: everything in the Control Panel in four groups, each on its
// own card, under the Control Panel's name and a search that narrows them as
// you type. Styled after Zirah USB Maker: a big, quiet heading and soft cards
// on the floating content panel.
Item {
    id: home
    property string query: ""
    signal queryEdited(string query)
    signal opened(string id)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var groups: Items.grouped(query)
    function focusSearch() { search.input.forceActiveFocus(); search.input.selectAll() }

    // A tile's words break only between words (or after a hyphen or slash).
    // A word wider than the tile, like German "Wiederherstellung", makes its
    // own text a little smaller instead; only at the smallest size may a word
    // still break inside (fitsAt says whether the widest word fits at the
    // size chosen; only when it doesn't may the text wrap anywhere). The
    // metrics measure at the full size.
    FontMetrics { id: labelMetrics; font.family: home.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
    FontMetrics { id: descMetrics; font.family: home.t.font; font.pixelSize: Theme.fs(11) }
    function widestWord(text, metrics) {
        let widest = 0
        for (const part of String(text).split(/\s+/))
            for (const piece of part.replace(/([-‐\/])/g, "$1\n").split("\n"))
                widest = Math.max(widest, metrics.advanceWidth(piece))
        return widest
    }
    function fitSize(text, room, metrics, size, smallest) {
        const widest = widestWord(text, metrics)
        return widest <= room - 2 ? size : Math.max(smallest, Math.floor(size * (room - 2) / widest))
    }
    function fitsAt(text, room, metrics, size, at) { return widestWord(text, metrics) * at / size <= room - 2 }

    // A line about each group, and the colour of its little mark
    readonly property var about: ({
        "Personal": { line: qsTr("How Zirah looks, sounds and speaks to you"), hue: "#EC4899" },
        "Hardware": { line: qsTr("Screens, sound, networks and the things you plug in"), hue: "#2563EB" },
        "System": { line: qsTr("Software, updates, backups and the computer itself"), hue: "#F97316" },
        "Security & Privacy": { line: qsTr("What may reach this computer, and what leaves it"), hue: "#15803D" }
    })

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        contentHeight: column.height + 40
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
            }
        }

        Column {
            id: column
            x: 24; y: 22
            width: flick.width - 48
            spacing: 16

            // The heading: the Control Panel's own icon and name, like the
            // USB Maker's sidebar, and the search on the right
            Item {
                width: parent.width
                height: Math.max(heading.height, search.height)
                Row {
                    id: heading
                    width: parent.width - search.width - 20
                    spacing: 14
                    FxIcon {
                        id: mark
                        anchors.verticalCenter: parent.verticalCenter
                        iconId: "controlpanel"
                        size: 52
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: heading.width - mark.width - heading.spacing
                        spacing: 2
                        Text {
                            text: qsTr("Control Panel")
                            color: home.c.text
                            font.family: home.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                        Text {
                            width: parent.width
                            text: qsTr("Everything about this computer, in one place.")
                            wrapMode: Text.Wrap
                            color: home.c.muted
                            font.family: home.t.font; font.pixelSize: Theme.fs(13)
                        }
                    }
                }
                Field {
                    id: search
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(340, parent.width * 0.42)
                    height: 36
                    name: qsTr("Search the Control Panel")
                    placeholder: qsTr("Search, for example “fonts” or “wifi”")
                    input.leftPadding: 24
                    text: home.query
                    onEdited: home.queryEdited(text)
                    onAccepted: {
                        // Enter opens the first match
                        if (home.groups.length) home.opened(Items.exact(home.groups, home.query).id)
                    }
                    PathIcon {
                        x: 11; anchors.verticalCenter: parent.verticalCenter
                        size: 15; lineWidth: 2
                        path: "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M20 20l-4-4"
                        color: home.c.muted
                    }
                    Component.onCompleted: input.forceActiveFocus()
                }
            }

            Repeater {
                model: home.groups
                delegate: Rectangle {
                    id: group
                    required property var modelData
                    readonly property var info: home.about[modelData.label] || { line: "", hue: home.c.accent }
                    readonly property var ink: Paint.hue(info.hue, home.t, home.c)
                    width: column.width
                    height: groupColumn.implicitHeight + 24
                    radius: home.c.radius + 2
                    color: home.c.card
                    border.width: 1
                    border.color: home.c.cardBorder

                    Column {
                        id: groupColumn
                        x: 14; y: 14
                        width: parent.width - 28
                        spacing: 8

                        // The group's name, a short line about it and how many
                        Row {
                            x: 4
                            width: parent.width - 8
                            spacing: 10
                            Rectangle {
                                id: dot
                                anchors.verticalCenter: parent.verticalCenter
                                width: 10; height: 10
                                radius: home.c.square ? 0 : 5
                                color: group.ink.mid
                            }
                            Text {
                                id: groupName
                                anchors.verticalCenter: parent.verticalCenter
                                text: group.modelData.name || group.modelData.label
                                color: home.c.text
                                font.family: home.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.max(0, parent.width - dot.width - groupName.width - count.width - 3 * parent.spacing)
                                elide: Text.ElideRight
                                text: group.info.line
                                color: home.c.muted
                                font.family: home.t.font; font.pixelSize: Theme.fs(12)
                            }
                            Text {
                                id: count
                                anchors.verticalCenter: parent.verticalCenter
                                text: home.query.length ? qsTr("%n match(es)", "", group.modelData.items.length) : ""
                                color: home.c.muted
                                font.family: home.t.font; font.pixelSize: Theme.fs(12)
                            }
                        }

                        Grid {
                            id: grid
                            readonly property int cols: Math.max(3, Math.min(8, Math.floor(width / 118)))
                            width: parent.width
                            columns: cols
                            spacing: 4
                            Repeater {
                                model: group.modelData.items
                                delegate: Item {
                                    id: cell
                                    required property var modelData
                                    // The mark for an app in its own window sits beside the label,
                                    // or on the picture's corner when a word of the label needs that room
                                    readonly property bool markBeside: home.fitsAt(modelData.label, cellColumn.width - 15, labelMetrics, Theme.fs(13), Theme.fs(13))
                                    width: (grid.width - (grid.cols - 1) * grid.spacing) / grid.cols
                                    height: cellColumn.implicitHeight + 22
                                    activeFocusOnTab: true
                                    Accessible.role: Accessible.Button
                                    Accessible.name: modelData.label + (modelData.id === "remote" && RemoteMark.on ? ", " + qsTr("On") : "") + ". " + modelData.desc
                                    Keys.onReturnPressed: home.opened(modelData.id)
                                    Keys.onSpacePressed: home.opened(modelData.id)

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: home.c.itemRadius + 3
                                        color: mouse.pressed ? Qt.darker(home.c.hover, 1.4) : (mouse.containsMouse || cell.activeFocus ? home.c.hover : "transparent")
                                        border.width: cell.activeFocus ? 2 : (mouse.containsMouse && !home.c.mono ? 1 : 0)
                                        border.color: cell.activeFocus ? home.c.accent : home.c.cardBorder
                                    }
                                    Column {
                                        id: cellColumn
                                        y: 12
                                        width: parent.width - 12; x: 6
                                        spacing: 7
                                        Tile {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            item: cell.modelData; size: 48
                                            scale: mouse.containsMouse && !Theme.reduceMotion ? 1.06 : 1
                                            Behavior on scale { NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutCubic } }
                                            // What's on now (Remote access), in amber on the picture's corner
                                            Rectangle {
                                                visible: cell.modelData.id === "remote" && RemoteMark.on
                                                x: parent.width - 14; y: -6
                                                width: onRow.implicitWidth + 12; height: 18
                                                radius: home.c.square ? 0 : 9
                                                // A solid pale amber (deep at night): the card may be see-through
                                                readonly property color w: home.c.warn
                                                color: home.c.mono ? home.c.bg
                                                     : Theme.dark ? Qt.rgba(w.r * 0.3, w.g * 0.3, w.b * 0.3, 1)
                                                     : Qt.rgba(1 - (1 - w.r) * 0.14, 1 - (1 - w.g) * 0.14, 1 - (1 - w.b) * 0.14, 1)
                                                border.width: 1
                                                border.color: home.c.mono ? home.c.text : Qt.rgba(home.c.warn.r, home.c.warn.g, home.c.warn.b, 0.45)
                                                Row {
                                                    id: onRow
                                                    anchors.centerIn: parent
                                                    spacing: 4
                                                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 6; height: 6; radius: home.c.square ? 0 : 3; color: home.c.mono ? home.c.text : home.c.warn }
                                                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("On"); color: home.c.mono ? home.c.text : home.c.warn; font.family: home.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                                                }
                                            }
                                            PathIcon {
                                                visible: !!cell.modelData.app && !cell.markBeside
                                                x: parent.width + 3; y: 1
                                                size: 11; lineWidth: 2.4
                                                path: "M7 17L17 7 M9 7h8v8"
                                                color: home.c.text
                                                Accessible.name: qsTr("Opens in its own window")
                                            }
                                        }
                                        Row {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            spacing: 4
                                            Text {
                                                // A word too long for the tile may use the tile's side margins too
                                                readonly property real inside: cellColumn.width - (cell.modelData.app && cell.markBeside ? 15 : 0)
                                                readonly property real room: inside + (home.fitsAt(text, inside, labelMetrics, Theme.fs(13), Theme.fs(13)) ? 0 : 8)
                                                readonly property int size: home.fitSize(text, room, labelMetrics, Theme.fs(13), Theme.fs(10))
                                                width: Math.min(implicitWidth, room)
                                                horizontalAlignment: Text.AlignHCenter
                                                wrapMode: home.fitsAt(text, room, labelMetrics, Theme.fs(13), size) ? Text.WordWrap : Text.Wrap
                                                text: cell.modelData.label
                                                color: home.c.text
                                                font.family: home.t.font; font.pixelSize: size; font.weight: Font.Medium
                                            }
                                            PathIcon {
                                                visible: !!cell.modelData.app && cell.markBeside
                                                anchors.verticalCenter: parent.verticalCenter
                                                size: 11; lineWidth: 2.4
                                                path: "M7 17L17 7 M9 7h8v8"
                                                color: home.c.text
                                                Accessible.name: qsTr("Opens in its own window")
                                            }
                                        }
                                        Text {
                                            readonly property int size: home.fitSize(text, width, descMetrics, Theme.fs(11), Theme.fs(9))
                                            width: parent.width
                                            horizontalAlignment: Text.AlignHCenter
                                            wrapMode: home.fitsAt(text, width, descMetrics, Theme.fs(11), size) ? Text.WordWrap : Text.Wrap
                                            text: cell.modelData.desc
                                            color: home.c.muted
                                            font.family: home.t.font; font.pixelSize: size
                                        }
                                    }
                                    MouseArea {
                                        id: mouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: home.opened(cell.modelData.id)
                                    }
                                    // The tools with a window of their own say so (the small arrow's meaning)
                                    HoverTip { target: cell; hovered: mouse.containsMouse && !!cell.modelData.app; text: qsTr("Opens in its own window") }
                                }
                            }
                        }
                    }
                }
            }

            Text {
                visible: home.groups.length === 0
                width: parent.width
                topPadding: 40
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Nothing in the Control Panel matches “%1”.").arg(home.query)
                color: home.c.muted
                font.family: home.t.font; font.pixelSize: Theme.fs(13)
            }
        }
    }
    ScrollBar {
        flickable: flick
        anchors.right: parent.right; anchors.rightMargin: 2
        y: 2; height: parent.height - 4
    }
}
