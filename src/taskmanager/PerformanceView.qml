import QtQuick
import Zirah.Ui
import Zirah.TaskManager

// Performance: processor, memory (with swap and compressed memory), network
// and graphics where the chip says, each over the last five minutes. The
// row at the top picks one.
Item {
    id: view
    property string current: "memory"
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var res: {
        for (const r of Monitor.resources) if (r.id === current) return r
        return Monitor.resources.length ? Monitor.resources[0] : null
    }
    // Each resource's colour; lighter on the dark themes' panels, so it reads
    function colorOf(r) { return c.mono ? c.text : (t.dark ? Qt.lighter(r.color, 1.5) : r.color) }
    function tint(col, a) { const q = Qt.color(col); return Qt.rgba(q.r, q.g, q.b, a) }
    // Memory's colour, for its parts
    readonly property color memInk: c.mono ? c.text : (t.dark ? Qt.lighter("#7C3AED", 1.5) : "#7C3AED")

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        contentHeight: main.height + 48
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
            id: main
            visible: view.res !== null
            x: 24; y: 16
            width: flick.width - 48
            spacing: 16

            Segmented {
                options: Monitor.resources.map(r => ({ label: r.label, value: r.id }))
                current: view.res ? view.res.id : ""
                onPicked: (v) => view.current = v
                Accessible.name: qsTr("Which one")
            }

            // The resource, what it is, and how much right now
            Item {
                width: parent.width; height: Math.max(heading.height, bigColumn.height)
                Row {
                    id: heading
                    width: parent.width - bigColumn.width - 20
                    spacing: 14
                    Rectangle {
                        id: swatch
                        anchors.verticalCenter: parent.verticalCenter
                        width: 44; height: 44
                        radius: view.c.square ? 0 : 12
                        color: view.c.mono ? view.c.bg : view.tint(view.res ? view.colorOf(view.res) : view.c.accent, view.t.dark ? 0.22 : 0.13)
                        border.width: view.c.mono ? 1 : 0
                        border.color: view.c.text
                        Graph {
                            anchors.fill: parent; anchors.margins: 9
                            grid: false; lineWidth: 1.6; capacity: 12
                            values: view.res ? view.res.history.slice(-12) : []
                            max: view.res ? view.res.max : 100
                            color: view.res ? view.colorOf(view.res) : view.c.text
                        }
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: heading.width - swatch.width - heading.spacing
                        spacing: 2
                        Text {
                            id: title
                            width: parent.width
                            elide: Text.ElideRight
                            text: view.res ? view.res.label : ""
                            color: view.c.text
                            font.family: view.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: view.res ? view.res.model : ""
                            color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(13)
                        }
                    }
                }
                Column {
                    id: bigColumn
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 0
                    Text {
                        id: big
                        anchors.right: parent.right
                        text: view.res ? view.res.big : ""
                        color: view.c.mono ? view.c.text : (view.res ? view.colorOf(view.res) : view.c.text)
                        font.family: view.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.DemiBold
                    }
                    Text {
                        anchors.right: parent.right
                        text: qsTr("now")
                        color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // The last five minutes, on a soft card
            Rectangle {
                width: parent.width; height: Math.max(200, Math.min(280, flick.height * 0.42))
                radius: view.c.radius + 2
                color: view.c.card
                border.width: 1; border.color: view.c.cardBorder
                Graph {
                    anchors.fill: parent
                    anchors.leftMargin: 12; anchors.rightMargin: 12; anchors.topMargin: 26; anchors.bottomMargin: 26
                    values: view.res ? view.res.history : []
                    max: view.res ? view.res.max : 100
                    color: view.res ? view.colorOf(view.res) : view.c.text
                    capacity: 150
                    Accessible.role: Accessible.Graphic
                    Accessible.name: view.res ? qsTr("%1 over the last 5 minutes").arg(view.res.label) : ""
                }
                Text { x: 12; y: 7; text: view.res ? view.res.scale : ""; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
                Text { x: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 7; text: qsTr("5 minutes ago"); color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
                Text { anchors.right: parent.right; anchors.rightMargin: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 7; text: qsTr("now"); color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
            }

            // How the memory is used (memory only)
            Card {
                visible: view.current === "memory"
                width: parent.width
                padding: 14
                spacing: 10
                Text { text: qsTr("How the memory is used"); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Rectangle {
                    width: parent.width; height: 22
                    radius: view.c.square ? 0 : 6
                    color: view.c.segBg
                    border.width: 1; border.color: view.c.mono ? view.c.text : view.c.divider
                    clip: true
                    Row {
                        x: 1; y: 1; height: parent.height - 2
                        Repeater {
                            model: Monitor.memoryParts
                            delegate: Rectangle {
                                required property var modelData
                                width: Math.max(0, (parent.parent.width - 2) * modelData.share)
                                height: parent.height
                                color: view.memInk
                                opacity: modelData.opacity
                            }
                        }
                    }
                }
                Flow {
                    width: parent.width
                    spacing: 18
                    Repeater {
                        model: Monitor.memoryParts
                        delegate: Row {
                            required property var modelData
                            spacing: 6
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 10; height: 10
                                radius: view.c.square ? 0 : 3
                                color: modelData.opacity > 0 ? view.memInk : view.c.segBg
                                opacity: modelData.opacity > 0 ? modelData.opacity : 1
                                border.width: 1; border.color: view.c.mono ? view.c.text : view.c.divider
                            }
                            Text { text: modelData.label; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13) }
                            Text { text: modelData.text; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        }
                    }
                }
            }

            // Swap: memory moved out to make room, in the swap file and in compressed memory
            Card {
                visible: view.current === "memory"
                width: parent.width
                padding: 14
                spacing: 10
                Item {
                    width: parent.width; height: swapTitle.implicitHeight
                    Text { id: swapTitle; text: qsTr("Swap"); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text {
                        anchors.left: swapTitle.right; anchors.leftMargin: 10
                        anchors.right: parent.right
                        anchors.baseline: swapTitle.baseline
                        elide: Text.ElideRight
                        text: Monitor.swapParts.length ? qsTr("Memory moved out to make room: slower to reach, so a lot in use means the memory is short.")
                                                       : qsTr("This computer has no swap.")
                        color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Rectangle {
                    visible: Monitor.swapParts.length > 0
                    width: parent.width; height: 14
                    radius: view.c.square ? 0 : 4
                    color: view.c.segBg
                    border.width: 1; border.color: view.c.mono ? view.c.text : view.c.divider
                    clip: true
                    Row {
                        x: 1; y: 1; height: parent.height - 2
                        Repeater {
                            model: Monitor.swapParts
                            delegate: Rectangle {
                                required property var modelData
                                width: Math.max(0, (parent.parent.width - 2) * modelData.share)
                                height: parent.height
                                color: view.memInk
                                opacity: modelData.opacity
                            }
                        }
                    }
                }
                Flow {
                    visible: Monitor.swapParts.length > 0
                    width: parent.width
                    spacing: 18
                    Repeater {
                        model: Monitor.swapParts
                        delegate: Row {
                            required property var modelData
                            spacing: 6
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 10; height: 10
                                radius: view.c.square ? 0 : 3
                                color: modelData.opacity > 0 ? view.memInk : view.c.segBg
                                opacity: modelData.opacity > 0 ? modelData.opacity : 1
                                border.width: 1; border.color: view.c.mono ? view.c.text : view.c.divider
                            }
                            Text { text: modelData.label; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13) }
                            Text { text: modelData.text; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        }
                    }
                }
            }

            Grid {
                id: stats
                width: parent.width
                columns: width > 640 ? 4 : 2
                spacing: 10
                Repeater {
                    model: view.res ? view.res.stats : []
                    delegate: Card {
                        required property var modelData
                        width: (stats.width - (stats.columns - 1) * stats.spacing) / stats.columns
                        padding: 10
                        spacing: 2
                        Text { width: parent.width; elide: Text.ElideRight; text: modelData.label; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
                        Text { width: parent.width; elide: Text.ElideRight; text: modelData.value; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                    }
                }
            }

            Card {
                visible: view.current === "memory"
                width: parent.width
                Item {
                    width: parent.width; height: 38
                    Text { x: 14; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Using the most memory"); color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider }
                }
                Repeater {
                    model: Monitor.topMemory
                    delegate: Item {
                        required property var modelData
                        width: parent.width; height: modelData.swap !== "" ? 38 : 32
                        Text { x: 14; width: 180; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: modelData.name; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13) }
                        Rectangle {
                            x: 206; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 206 - 126; height: 8
                            radius: view.c.square ? 0 : 4
                            color: view.c.segBg
                            border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                            Rectangle { width: Math.max(parent.height, parent.width * modelData.share); height: parent.height; radius: parent.radius; color: view.memInk }
                        }
                        Column {
                            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                            Text { anchors.right: parent.right; text: modelData.text; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13) }
                            Text { anchors.right: parent.right; visible: modelData.swap !== ""; text: modelData.swap; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                    }
                }
                Item { width: 1; height: 6 }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.rightMargin: 2; y: 2; height: parent.height - 4 }
}
