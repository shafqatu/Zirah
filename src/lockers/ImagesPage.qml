import QtQuick
import Zirah.Ui
import Zirah.Lockers

// Images: the space used (and Clean up), getting an image (search Docker
// Hub and Quay, or a full name; whether it fits this computer and its size
// before anything downloads; progress while it comes), and the images here.
Item {
    id: page
    readonly property var hero: Look.heroOf("#0D9488")
    readonly property var disk: Lockers.disk
    readonly property var partColors: Look.mono ? [Look.ink, Look.ink, Look.ink, Look.ink] : ["#2563EB", "#2563EB", "#E95420", "#F59E0B"]

    Column {
        id: top
        x: 18; y: 14
        width: parent.width - 36
        spacing: 12
        PageHeader {
            width: parent.width
            title: qsTr("Images")
            sub: qsTr("The starting points containers and boxes are made from.")
            PushButton { text: qsTr("Check for newer"); onClicked: { Lockers.checkForNewer(); win.toast(qsTr("Asking each image’s registry…")) } }
        }

        // ---- space used ----
        Rectangle {
            width: parent.width
            height: 96
            radius: Look.heroR
            border.width: 1
            border.color: page.hero.border
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: page.hero.a }
                GradientStop { position: 1; color: page.hero.b }
            }
            Column {
                x: 18; y: 14
                width: parent.width - 18 - 210
                spacing: 8
                Row {
                    spacing: 10
                    Text { anchors.baseline: big.baseline; text: qsTr("SPACE USED"); color: page.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text { id: big; text: Lockers.niceSize(page.disk.total || 0); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold }
                    Text { anchors.baseline: big.baseline; text: qsTr("on your encrypted disk, %1 still free").arg(Lockers.niceSize(page.disk.free || 0)); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
                Rectangle {
                    width: parent.width; height: 16
                    radius: Look.square ? 0 : 8
                    color: Look.track
                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                    clip: true
                    Row {
                        anchors.fill: parent
                        Repeater {
                            model: page.disk.parts || []
                            delegate: Item {
                                required property var modelData
                                required property int index
                                width: page.disk.total > 0 ? modelData.bytes / page.disk.total * parent.width : 0
                                height: parent.height
                                clip: true
                                Rectangle { anchors.fill: parent; color: page.partColors[index]; opacity: index === 1 && !Look.mono ? 0.35 : 1 }
                                // Unused: stripes
                                Repeater {
                                    model: index === 1 ? Math.ceil(parent.width / 6) + 3 : 0
                                    Rectangle { required property int index; x: index * 6 - 8; y: -4; width: 2.5; height: 26; rotation: 35; color: page.partColors[1] }
                                }
                            }
                        }
                    }
                }
                Row {
                    spacing: 14
                    Repeater {
                        model: page.disk.parts || []
                        delegate: Row {
                            required property var modelData
                            required property int index
                            spacing: 6
                            Rectangle { width: 10; height: 10; radius: Look.square ? 0 : 2; color: page.partColors[index]; opacity: index === 1 && !Look.mono ? 0.5 : 1; anchors.verticalCenter: parent.verticalCenter; border.width: Look.mono && index > 0 ? 1 : 0; border.color: Look.ink }
                            Text { text: modelData.label; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                            Text { text: Lockers.niceSize(modelData.bytes); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                }
            }
            Column {
                anchors.right: parent.right; anchors.rightMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                width: 178
                spacing: 6
                PushButton {
                    width: parent.width
                    text: qsTr("Clean up %1").arg(Lockers.niceSize(page.disk.unused || 0))
                    enabled: (page.disk.unused || 0) > 0
                    onClicked: win.ask(qsTr("Remove the unused images?"),
                                       qsTr("Images no container or box uses are removed (%1). They can be downloaded again. Containers, boxes and saved data stay.").arg(Lockers.niceSize(page.disk.unused || 0)),
                                       qsTr("Clean up"), () => Lockers.cleanUp())
                }
                Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: qsTr("Only images nothing uses."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
            }
        }
    }

    // ---- get an image ----
    Item {
        id: left
        anchors.top: top.bottom; anchors.topMargin: 12
        anchors.left: parent.left; anchors.leftMargin: 18
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        width: Math.min(400, (parent.width - 48) * 0.52)
        Text { id: getLabel; text: qsTr("Get an image"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        Field {
            id: searchField
            anchors.top: getLabel.bottom; anchors.topMargin: 6
            width: parent.width
            placeholder: qsTr("Search Docker Hub and Quay, or type a full name")
            onAccepted: Lockers.search(text)
        }
        Text {
            id: note
            anchors.top: searchField.bottom; anchors.topMargin: 6
            width: parent.width; wrapMode: Text.Wrap
            visible: text !== ""
            text: Lockers.searching ? qsTr("Searching…") : (Lockers.searchNote !== "" ? Lockers.searchNote
                  : (searchField.text === "" && Lockers.results.count === 0 ? qsTr("Press Enter to search. A full name such as ghcr.io/owner/app:1.2 is checked directly (GitHub’s registry can’t be searched).") : ""))
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        ListView {
            id: results
            anchors.top: note.visible ? note.bottom : searchField.bottom; anchors.topMargin: 8
            anchors.bottom: pullsCol.top; anchors.bottomMargin: 8
            width: parent.width
            clip: true
            spacing: 7
            model: Lockers.results
            delegate: Rectangle {
                id: res
                required property string ref
                required property string name
                required property string description
                required property bool official
                required property string registry
                required property string letter
                required property string hue
                required property bool checked
                required property bool fits
                required property var arches
                required property string sizeText
                required property string error
                required property bool here
                width: results.width
                height: resCol.implicitHeight + 18
                radius: Look.ir
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                Tile { x: 11; y: 10; size: 32; letter: res.letter; hue: res.hue }
                Column {
                    id: resCol
                    x: 53; y: 9
                    width: parent.width - 53 - getButton.width - 22
                    spacing: 3
                    Row {
                        spacing: 6
                        Text { text: res.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Pill { anchors.verticalCenter: parent.verticalCenter; fontSize: 10.5; strong: true; tone: res.official ? "info" : "none"; text: res.official ? qsTr("Official") : qsTr("Community") }
                    }
                    Text { width: parent.width; elide: Text.ElideMiddle; text: res.ref.replace(/:latest$/, ""); color: Theme.c.muted; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(10.5) }
                    Text { visible: res.description !== ""; width: parent.width; elide: Text.ElideRight; text: res.description; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    Row {
                        spacing: 5
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.4; path: !res.checked ? Look.icons.clock : (res.error !== "" || !res.fits ? Look.icons.warn : Look.icons.ok)
                                   color: !res.checked ? Theme.c.muted : (res.error !== "" || !res.fits ? Look.tone("warn").ink : Look.tone("ok").ink) }
                        Text {
                            text: !res.checked ? qsTr("Checking with %1…").arg(res.registry)
                                  : res.error !== "" ? res.error
                                  : !res.fits ? qsTr("Made for %1 only: can’t run on this computer").arg(res.arches.join(", ") || "another chip")
                                  : (res.here ? qsTr("Here already · ") : "") + qsTr("Made for this computer (%1)").arg(Lockers.arch) + (res.sizeText !== "" ? qsTr(" · %1 to download").arg(res.sizeText) : "")
                            color: !res.checked ? Theme.c.muted : (res.error !== "" || !res.fits ? Look.tone("warn").ink : Look.tone("ok").ink)
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
                PushButton {
                    id: getButton
                    anchors.right: parent.right; anchors.rightMargin: 11
                    anchors.verticalCenter: parent.verticalCenter
                    text: res.here ? qsTr("Use") : qsTr("Get")
                    primary: res.official && !res.here
                    fontSize: 12
                    enabled: !res.checked || (res.fits && res.error === "")
                    onClicked: res.here ? win.newContainer(res.ref) : win.whenDownloading(res.ref, res.sizeText, () => Lockers.pull(res.ref))
                }
            }
        }
        // Downloads under way
        Column {
            id: pullsCol
            anchors.bottom: parent.bottom
            width: parent.width
            spacing: 7
            Repeater {
                model: Lockers.pulls
                delegate: Rectangle {
                    id: pl
                    required property var modelData
                    width: pullsCol.width
                    height: plCol.implicitHeight + 18
                    radius: Look.ir
                    color: modelData.error !== "" ? Look.tone("bad").soft : Look.accentSoft
                    border.width: 1
                    border.color: Look.mono ? Look.ink : (modelData.error !== "" ? Look.tone("bad").ink : Look.rgba(Look.accent, 0.45))
                    Column {
                        id: plCol
                        x: 12; y: 9
                        width: parent.width - 24
                        spacing: 7
                        Row {
                            width: parent.width
                            Text {
                                width: parent.width - doneText.width
                                elide: Text.ElideMiddle
                                text: (pl.modelData.finished ? (pl.modelData.error !== "" ? qsTr("Couldn’t get %1") : qsTr("Got %1")) : qsTr("Getting %1")).arg(pl.modelData.ref.replace(/^docker\.io\/(library\/)?/, ""))
                                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                            }
                            Text {
                                id: doneText
                                text: pl.modelData.finished ? qsTr("Close") : pl.modelData.text
                                color: pl.modelData.finished ? Look.accent : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                Accessible.role: pl.modelData.finished ? Accessible.Button : Accessible.StaticText
                                Accessible.name: text
                                MouseArea { anchors.fill: parent; enabled: pl.modelData.finished; cursorShape: Qt.PointingHandCursor; onClicked: Lockers.dismissPull(pl.modelData.ref) }
                            }
                        }
                        Rectangle {
                            visible: pl.modelData.error === ""
                            width: parent.width; height: 7; radius: 3.5
                            color: Look.track
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            Rectangle {
                                height: parent.height; radius: 3.5
                                width: parent.width * (pl.modelData.finished ? 1 : (pl.modelData.total > 0 ? pl.modelData.current / pl.modelData.total : 0.04))
                                color: Look.accentFill
                                Behavior on width { NumberAnimation { duration: Theme.dur } }
                            }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: pl.modelData.error !== "" ? pl.modelData.error : qsTr("Each part is checked against its fingerprint before it is used.")
                            color: pl.modelData.error !== "" ? Look.tone("bad").ink : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
            }
        }
    }

    // ---- on this computer ----
    Item {
        anchors.top: top.bottom; anchors.topMargin: 12
        anchors.left: left.right; anchors.leftMargin: 12
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        Text { id: hereLabel; text: qsTr("On this computer · %n image(s)", "", Lockers.images.count); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        Rectangle {
            anchors.top: hereLabel.bottom; anchors.topMargin: 6
            anchors.bottom: parent.bottom
            width: parent.width
            radius: Look.ir + 2
            color: Look.card
            border.width: 1; border.color: Look.cardBorder
            clip: true
            ListView {
                id: imgList
                anchors.fill: parent
                clip: true
                model: Lockers.images
                boundsBehavior: Flickable.StopAtBounds
                delegate: Item {
                    id: im
                    required property string key
                    required property string name
                    required property string registry
                    required property string repo
                    required property string tag
                    required property string sizeText
                    required property string createdText
                    required property var usedBy
                    required property bool inUse
                    required property string box
                    required property string letter
                    required property string hue
                    required property string newer
                    required property int pulling
                    width: imgList.width
                    height: 50
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
                    Tile { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 26; letter: im.letter; hue: im.hue; box: im.box !== "" }
                    Column {
                        x: 45; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 45 - usePill.width - sizeT.width - bin.width - 40
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideRight; text: im.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideMiddle; text: im.createdText; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    Pill {
                        id: usePill
                        anchors.right: sizeT.left; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        tone: im.pulling >= 0 ? "info" : (im.pulling === -1 ? "bad" : (im.newer === "newer" ? "warn" : (im.inUse ? "ok" : "warn")))
                        text: im.pulling >= 0 ? qsTr("Getting · %1%").arg(im.pulling) : im.pulling === -1 ? qsTr("Didn’t arrive")
                              : im.newer === "newer" ? qsTr("Newer version out")
                              : im.box !== "" ? qsTr("Box %1").arg(im.box)
                              : im.inUse ? qsTr("Used by %1").arg(im.usedBy[0] + (im.usedBy.length > 1 ? " +" + (im.usedBy.length - 1) : "")) : qsTr("Unused")
                    }
                    Text { id: sizeT; anchors.right: bin.left; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; width: 58; horizontalAlignment: Text.AlignRight; text: im.sizeText; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    IconButton {
                        id: bin
                        anchors.right: parent.right; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        visible: im.box === ""
                        icon: im.inUse || im.pulling >= -1 ? "plus" : "trash"
                        label: im.inUse ? qsTr("New container from %1").arg(im.name) : qsTr("Remove %1").arg(im.name)
                        enabled: im.pulling < -1
                        onClicked: {
                            if (im.inUse) { win.newContainer(im.registry + "/" + im.repo + ":" + im.tag); return }
                            win.popMenu(bin, [{ id: "make", label: qsTr("New container from it") }, { id: "remove", label: qsTr("Remove"), danger: true }],
                                        (what) => what === "make" ? win.newContainer(im.registry + "/" + im.repo + ":" + im.tag) : Lockers.removeImage(im.key))
                        }
                    }
                }
            }
            ScrollBar { flickable: imgList; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 10 }
            Text {
                anchors.centerIn: parent
                width: parent.width - 40; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                visible: Lockers.images.count === 0
                text: qsTr("No images yet. Search on the left, or make a Linux box: its image comes by itself.")
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }
}
