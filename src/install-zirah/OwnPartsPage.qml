import QtQuick
import Zirah.Ui
import Zirah.InstallZirah

// Choose my own, page 2 of 3: Zirah's room drawn with its parts in it, then
// Your files (its kind: ext4, btrfs or XFS, and its size: all the room left
// or a size of its own), the extra places (Shared: exFAT; Zirah only:
// encrypted) and what's always the same (the start-up part, the two sealed
// copies, no swap part)
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var plan: host ? host.own : null
    readonly property var disk: host ? host.disk : null
    readonly property string lockD: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"
    property bool adding: false
    property int editing: -1                 // the place being named and sized
    onEditingChanged: if (plan && editing >= 0 && editing < plan.places.length) nameField.text = plan.places[editing].name

    function hueOf(h) { return Look.hue(h) }
    // A small "can / can't" chip
    component Chip: Rectangle {
        id: chip
        property bool yes: true
        property string text: ""
        readonly property var tone: yes ? Look.tone.ok : Look.tone.warn
        // As wide as its card at most: longer words go to a second line
        readonly property real most: parent ? parent.width : 1000
        width: chipRow.implicitWidth + 12; height: Math.max(19, chipText.height + 3)
        radius: page.k.pillR
        color: tone.soft
        border.width: Look.mono ? 1 : 0; border.color: Look.ink
        Row {
            id: chipRow
            x: 6; anchors.verticalCenter: parent.verticalCenter
            spacing: 3
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 3.2; path: chip.yes ? "M5 12.5l4.5 4.5L19 7.5" : "M6 6l12 12 M18 6L6 18"; color: chip.tone.ink }
            Text { id: chipText; width: Math.min(implicitWidth, chip.most - 12 - 13); wrapMode: Text.Wrap; anchors.verticalCenter: parent.verticalCenter; text: chip.text; color: chip.tone.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
        }
    }

    PageBody {
        anchors.fill: parent
        Column {
            id: content
            width: parent.width
            spacing: 12

            OwnHead {
                width: parent.width
                host: page.host
                at: 1
                title: page.plan ? qsTr("How should Zirah use its %1?").arg(Setup.gb(page.plan.room.size)) : ""
                sub: qsTr("Pick the kind of Your files and its size, and add places if you like.")
            }

            // Zirah's room, its parts in it
            Column {
                width: parent.width
                spacing: 6
                Text {
                    text: page.plan && page.disk ? qsTr("Zirah’s room · %1 on %2").arg(Setup.gb(page.plan.room.size)).arg(page.disk.model) : ""
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
                DiskBar {
                    width: parent.width; height: 40
                    labelSize: 12
                    separators: true
                    centered: true
                    parts: page.plan ? page.plan.roomPieces(true) : []
                }
            }

            Row {
                id: cols
                width: parent.width
                spacing: 12
                readonly property real tall: page.height - y - 47 - 10
                readonly property real leftW: (width - spacing) * 1.42 / 2.42

                // ---- Your files: its kind and size ----
                Tile {
                    big: true
                    width: cols.leftW
                    height: Math.max(cols.tall, filesCol.implicitHeight + 26)
                    Column {
                        id: filesCol
                        x: 15; y: 13
                        width: parent.width - 30
                        spacing: 9
                        Item {
                            width: parent.width; height: Math.max(20, children[0].implicitHeight)   // taller text (Nastaliq) makes it taller
                            Row {
                                id: filesHead
                                spacing: 8
                                anchors.verticalCenter: parent.verticalCenter
                                DiskBar { anchors.verticalCenter: parent.verticalCenter; width: 12; height: 12; radius: Look.square ? 0 : 3; parts: [Look.piece("files", 1)] }
                                Text { text: qsTr("Your files"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                            }
                            Row {
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                spacing: 5
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; path: page.lockD; color: page.k.muted }
                                Text {
                                    // Cut short rather than over the heading
                                    width: Math.min(implicitWidth, filesHead.parent.width - filesHead.width - 12 - 18)
                                    elide: Text.ElideRight
                                    text: Setup.facts.tpm === false ? qsTr("Encrypted") : qsTr("Encrypted, and opened by this computer’s chip")
                                    color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                            }
                        }
                        Text { text: qsTr("Kind"); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        Row {
                            id: kinds
                            width: parent.width
                            spacing: 8
                            readonly property real tall: {
                                let h = 0
                                for (let i = 0; i < children.length; ++i) if (children[i].wanted) h = Math.max(h, children[i].wanted)
                                return h
                            }
                            Repeater {
                                model: [
                                    { id: "ext4", name: "ext4", d: "M4 4h16v4H4z M4 10h16v4H4z M4 16h16v4H4z", hue: "#2563EB", shrinks: true,
                                      sub: qsTr("The usual one. Tried and steady, and what Zirah picks.") },
                                    { id: "btrfs", name: "btrfs", d: "M12 2v7 M8.5 6L12 9.5 15.5 6 M12 22v-7 M8.5 18l3.5-3.5 3.5 3.5 M4 12h16", hue: "#7C3AED", shrinks: true,
                                      sub: qsTr("Packs files as it saves them, so more fits on the disk.") },
                                    { id: "xfs", name: "XFS", d: "M9 3h7l4 4v14H9z M16 3v4h4 M2 10h4 M1 14h5 M2 18h4", hue: "#0891B2", shrinks: false,
                                      sub: qsTr("Quick with very large files, like videos and disk images.") }
                                ]
                                delegate: Tile {
                                    id: kind
                                    required property var modelData
                                    readonly property bool on: !!page.plan && page.plan.format === modelData.id
                                    readonly property var h: page.hueOf(modelData.hue)
                                    readonly property real wanted: kindCol.implicitHeight + 20
                                    width: (kinds.width - 16) / 3
                                    height: Math.max(kinds.tall, wanted)
                                    color: on ? page.k.accSoft : page.k.tile
                                    edge: on ? page.k.acc : page.k.ringOff
                                    edgeWidth: on ? 2 : 1
                                    Accessible.role: Accessible.RadioButton
                                    Accessible.name: modelData.name
                                    Accessible.checked: on
                                    Column {
                                        id: kindCol
                                        x: 11; y: 10
                                        width: parent.width - 22
                                        spacing: 6
                                        Item {
                                            width: parent.width; height: 30
                                            Radio { width: 16; height: 16; anchors.verticalCenter: parent.verticalCenter; on: kind.on }
                                            Text {
                                                x: 24; anchors.verticalCenter: parent.verticalCenter
                                                text: kind.modelData.name
                                                color: page.k.text
                                                font.family: page.k.mono; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                                            }
                                            IconBox {
                                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                                width: 30; height: 30; iconSize: 17
                                                path: kind.modelData.d
                                                color: kind.h.soft; ink: kind.h.ink
                                            }
                                        }
                                        Text {
                                            width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1
                                            text: kind.modelData.sub
                                            color: page.k.muted
                                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                        }
                                        Flow {
                                            width: parent.width
                                            spacing: 4
                                            Chip { yes: true; text: qsTr("Grows") }
                                            Chip { yes: kind.modelData.shrinks; text: kind.modelData.shrinks ? qsTr("Shrinks") : qsTr("Can’t shrink") }
                                        }
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        enabled: !kind.on
                                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: page.plan.format = kind.modelData.id
                                    }
                                }
                            }
                        }
                        Text { text: qsTr("Size"); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        // All the room left, or a size of its own
                        Column {
                            width: parent.width
                            spacing: 8
                            Item {
                                width: parent.width; height: Math.max(20, children[0].implicitHeight)   // taller text (Nastaliq) makes it taller
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: allText.text
                                Accessible.checked: !!page.plan && !page.plan.ownSize
                                Row {
                                    spacing: 9
                                    anchors.verticalCenter: parent.verticalCenter
                                    Radio { width: 16; height: 16; anchors.verticalCenter: parent.verticalCenter; on: !!page.plan && !page.plan.ownSize }
                                    Text {
                                        id: allText
                                        text: page.plan ? qsTr("All the room left · %1").arg(Setup.gb(page.plan.filesAll)) : ""
                                        color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                    }
                                    Text { anchors.baseline: allText.baseline; text: qsTr("As today: nothing stays empty."); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                                }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.plan.ownSize = false }
                            }
                            Item {
                                width: parent.width; height: Math.max(20, children[0].implicitHeight)   // taller text (Nastaliq) makes it taller
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: setText.text
                                Accessible.checked: !!page.plan && page.plan.ownSize
                                Row {
                                    spacing: 9
                                    anchors.verticalCenter: parent.verticalCenter
                                    Radio { width: 16; height: 16; anchors.verticalCenter: parent.verticalCenter; on: !!page.plan && page.plan.ownSize }
                                    Text { id: setText; text: qsTr("A size of my own"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        const pl = page.plan
                                        if (!(pl.filesBytes > 0)) pl.filesBytes = Math.max(pl.filesMin, Math.round(pl.filesMax * 0.7 / 1e9) * 1e9)
                                        pl.ownSize = true
                                    }
                                }
                            }
                            // The slider: from 30 GB to all the room left
                            Column {
                                visible: !!page.plan && page.plan.ownSize
                                x: 25
                                width: parent.width - 25
                                spacing: 5
                                Row {
                                    width: parent.width
                                    spacing: 10
                                    ValueSlider {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 88
                                        from: page.plan ? page.plan.filesMin : 0
                                        to: page.plan ? Math.max(page.plan.filesMin, page.plan.filesMax) : 1
                                        step: 1e9
                                        value: page.plan ? page.plan.files : 0
                                        name: qsTr("Your files’ size")
                                        onMoved: (v) => page.plan.filesBytes = Math.round(v / 1e9) * 1e9
                                    }
                                    Rectangle {
                                        width: 78; height: 26
                                        radius: Theme.c.fieldRadius
                                        color: Theme.c.fieldBg
                                        border.width: 1; border.color: Theme.c.fieldBorder
                                        Text {
                                            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                                            text: page.plan ? Setup.gb(page.plan.files) : ""
                                            color: Theme.c.fieldText
                                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                        }
                                    }
                                }
                                Item {
                                    width: parent.width - 88; height: 14
                                    Text { text: page.plan ? Setup.gb(page.plan.filesMin) : ""; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                                    Text { anchors.right: parent.right; text: page.plan ? Setup.gb(page.plan.filesMax) : ""; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                                }
                                Text {
                                    width: parent.width; wrapMode: Text.Wrap
                                    text: !page.plan ? "" : page.plan.format === "xfs"
                                          ? qsTr("%1 stays empty. XFS can grow into it later, but never shrink back.").arg(Setup.gb(page.plan.empty))
                                          : qsTr("%1 stays empty. Disks can grow Your files into it later.").arg(Setup.gb(page.plan.empty))
                                    color: page.k.muted
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                            }
                        }
                    }
                }

                // ---- the places, and what's always the same ----
                Column {
                    width: cols.width - cols.leftW - cols.spacing
                    spacing: 12
                    Tile {
                        id: placesCard
                        big: true
                        width: parent.width
                        height: placesCol.implicitHeight + 26
                        Column {
                            id: placesCol
                            x: 15; y: 13
                            width: parent.width - 30
                            spacing: 9
                            Text { text: qsTr("Extra places"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                            Repeater {
                                model: page.plan ? page.plan.places : []
                                delegate: Rectangle {
                                    id: place
                                    required property var modelData
                                    required property int index
                                    readonly property bool open: page.editing === index
                                    readonly property bool nameOk: page.plan.placeNameOk(modelData.name)
                                    width: placesCol.width
                                    height: 48
                                    radius: page.k.ir
                                    color: page.k.tile
                                    border.width: 1
                                    border.color: nameOk ? page.k.tileBorder : Look.tone.bad.line
                                    Item {
                                        width: parent.width; height: 48
                                        Rectangle {
                                            x: 10; anchors.verticalCenter: parent.verticalCenter
                                            width: 30; height: 30
                                            radius: page.k.rowR
                                            color: "transparent"
                                            clip: true
                                            DiskBar { anchors.fill: parent; radius: page.k.rowR; parts: [Look.piece(place.modelData.kind === "shared" ? "shared" : "files", 1)] }
                                            PathIcon {
                                                anchors.centerIn: parent; size: 16; lineWidth: 2.2
                                                path: place.modelData.kind === "shared" ? "M4 7h16v12H4z M4 7l3-3h5l2 3" : page.lockD
                                                color: Look.mono ? Look.ink : "#FFFFFF"
                                            }
                                        }
                                        Column {
                                            x: 50; anchors.verticalCenter: parent.verticalCenter
                                            width: parent.width - x - 36
                                            spacing: 1
                                            Text { width: parent.width; elide: Text.ElideRight; text: place.modelData.name; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                            Text {
                                                width: parent.width; elide: Text.ElideRight
                                                text: place.modelData.kind === "shared" ? qsTr("exFAT · %1 · Windows and Macs can open it").arg(Setup.gb(place.modelData.bytes))
                                                                                         : qsTr("Encrypted · %1 · Only Zirah opens it").arg(Setup.gb(place.modelData.bytes))
                                                color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                            }
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: page.editing = place.open ? -1 : place.index
                                        }
                                        // Remove it
                                        Item {
                                            id: removePlace
                                            anchors.right: parent.right; anchors.rightMargin: 6
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 26; height: 26
                                            Accessible.role: Accessible.Button
                                            Accessible.name: qsTr("Remove %1").arg(place.modelData.name)
                                            PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.4; path: "M6 6l12 12 M18 6L6 18"; color: page.k.muted }
                                            MouseArea {
                                                id: removePlaceMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: { page.editing = -1; page.plan.removePlace(place.index) }
                                            }
                                            HoverTip { target: removePlace; hovered: removePlaceMouse.containsMouse; text: qsTr("Remove %1").arg(place.modelData.name) }
                                        }
                                    }
                                }
                            }
                            // The chosen place's name and size (outside the list, which is made again as they change)
                            Column {
                                id: editor
                                readonly property var at: page.plan && page.editing >= 0 && page.editing < page.plan.places.length ? page.plan.places[page.editing] : null
                                visible: !!at
                                width: parent.width
                                spacing: 6
                                Field {
                                    id: nameField
                                    width: parent.width
                                    warn: !!editor.at && !page.plan.placeNameOk(editor.at.name)
                                    name: qsTr("The place’s name")
                                    input.maximumLength: 40
                                    onEdited: page.plan.setPlace(page.editing, { name: text })
                                }
                                ValueSlider {
                                    width: parent.width
                                    from: 1e9; to: editor.at ? page.plan.placeMax(page.editing) : 1e9; step: 1e9
                                    value: editor.at ? editor.at.bytes : 1e9
                                    name: qsTr("The place’s size")
                                    onMoved: (v) => {
                                        page.plan.setPlace(page.editing, { bytes: Math.round(v / 1e9) * 1e9 })
                                        if (page.plan.ownSize) page.plan.filesBytes = Math.min(page.plan.filesBytes, page.plan.filesMax)
                                    }
                                }
                            }
                            // Add a place: then pick its kind
                            Tile {
                                visible: !!page.plan && page.plan.places.length < page.plan.maxPlaces && page.plan.placesRoom - page.plan.placesBytes >= 1e9
                                dashed: true
                                width: parent.width; height: 32
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Add a place")
                                Row {
                                    anchors.centerIn: parent
                                    spacing: 6
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.4; path: "M12 5v14 M5 12h14"; color: page.k.acc }
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Add a place"); color: page.k.acc; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.adding = !page.adding }
                            }
                            Row {
                                id: placeKinds
                                visible: (page.adding || (!!page.plan && page.plan.places.length === 0)) && !!page.plan && page.plan.places.length < page.plan.maxPlaces
                                         && page.plan.placesRoom - page.plan.placesBytes >= 1e9
                                width: parent.width
                                spacing: 8
                                Repeater {
                                    model: [{ kind: "shared", d: "M3 7h18v12H3z M3 7l3-3h5l2 3", title: qsTr("Shared"), sub: qsTr("exFAT, not encrypted. Windows and Macs open it too.") },
                                            { kind: "zirah", d: page.lockD, title: qsTr("Zirah only"), sub: qsTr("Encrypted, like Your files. Only Zirah opens it.") }]
                                    delegate: Tile {
                                        id: pk
                                        required property var modelData
                                        dashed: true
                                        width: (placeKinds.width - 8) / 2
                                        height: pkCol.implicitHeight + 18
                                        Accessible.role: Accessible.Button
                                        Accessible.name: modelData.title
                                        Column {
                                            id: pkCol
                                            x: 10; y: 9
                                            width: parent.width - 20
                                            spacing: 5
                                            Row {
                                                spacing: 7
                                                Rectangle {
                                                    width: 22; height: 22; radius: page.k.boxR; color: "transparent"; clip: true
                                                    DiskBar { anchors.fill: parent; radius: page.k.boxR; parts: [Look.piece(pk.modelData.kind === "shared" ? "shared" : "files", 1)] }
                                                    PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.4; path: pk.modelData.d; color: Look.mono ? Look.ink : "#FFFFFF" }
                                                }
                                                Text { anchors.verticalCenter: parent.verticalCenter; text: pk.modelData.title; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                            }
                                            Text { width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1; text: pk.modelData.sub; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: { page.plan.addPlace(pk.modelData.kind); page.adding = false; page.editing = page.plan.places.length - 1 }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    // The swap part (0.9.6): any size that leaves Your files its least, or none
                    SwapSize {
                        id: swapCard
                        width: parent.width
                        stacked: true
                        value: page.plan ? page.plan.swap : 0
                        most: page.plan ? page.plan.swapMax : 0
                        choice: page.plan ? page.plan.swapAuto : 0
                        onMoved: (bytes) => { page.plan.swapAsked = bytes; if (page.plan.ownSize) page.plan.filesBytes = Math.min(page.plan.filesBytes, page.plan.filesMax) }
                        onReset: page.plan.swapAsked = -1
                    }
                    // What's always the same
                    Tile {
                        big: true
                        width: parent.width
                        height: Math.max(alwaysCol.implicitHeight + 26, cols.tall - placesCard.height - swapCard.height - 24)
                        Column {
                            id: alwaysCol
                            x: 15; y: 13
                            width: parent.width - 30
                            spacing: 8
                            Row {
                                spacing: 6
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: page.lockD; color: page.k.muted }
                                Text { text: qsTr("Always the same"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                            }
                            Repeater {
                                model: page.plan ? [
                                    page.plan.needBoot ? [Look.piece("gold", 1), qsTr("Zirah’s start-up"), Setup.gb(page.plan.bootBytes)]
                                                       : [Look.piece("winBoot", 1), qsTr("Zirah’s start files, on the start-up part that’s there"), ""],
                                    [Look.piece("sys", 1), qsTr("Two copies of Zirah, sealed"), Setup.gb(2 * page.plan.copyBytes)]] : []
                                delegate: Item {
                                    required property var modelData
                                    width: alwaysCol.width; height: Math.max(18, alwaysText.implicitHeight)
                                    DiskBar {
                                        visible: !!parent.modelData[0]
                                        y: 3; width: 12; height: 12; radius: Look.square ? 0 : 3
                                        parts: parent.modelData[0] ? [parent.modelData[0]] : []
                                    }
                                    Rectangle {
                                        visible: !parent.modelData[0]
                                        y: 3; width: 12; height: 12; radius: Look.square ? 0 : 3
                                        color: "transparent"; border.width: 1; border.color: page.k.line
                                    }
                                    Text {
                                        id: alwaysText
                                        x: 21; width: parent.width - x - 60
                                        wrapMode: Text.Wrap
                                        text: parent.modelData[1]
                                        color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                                    }
                                    Text { anchors.right: parent.right; text: parent.modelData[2]; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        text: !page.plan ? "" : page.plan.empty >= 1e6
              ? qsTr("Used %1 of %2 · %3 stays empty").arg(Setup.gb(page.plan.room.size - page.plan.empty)).arg(Setup.gb(page.plan.room.size)).arg(Setup.gb(page.plan.empty))
              : qsTr("Used %1 of %2").arg(Setup.gb(page.plan.room.size)).arg(Setup.gb(page.plan.room.size))
        Btn { text: qsTr("Back"); onClicked: page.host.backward("parts") }
        Btn {
            text: qsTr("Next")
            kind: "primary"
            enabled: !!page.plan && page.plan.canGoOn && page.plan.placesOk
            onClicked: page.host.forward("parts")
        }
    }
}
