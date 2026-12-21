import QtQuick
import Zirah.Ui
import Zirah.Store

// Discover, as on the board: today's pick on a deep card with its picture,
// the categories as tiles, the newest releases from checked publishers, and
// where terminal tools and website packages go instead.
Item {
    id: page
    readonly property var t: Theme.t
    readonly property var home: Store.revision >= 0 ? Store.home() : ({})
    readonly property var hero: home.hero || null
    readonly property var deep: Look.deepOf(hero ? hero.hue : "#2563EB")

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 22; y: 18
            width: flick.width - 44
            spacing: 14

            Item {
                width: parent.width; height: 46
                Column {
                    spacing: 2
                    Text { text: qsTr("Discover"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold }
                    Text {
                        text: Store.communityOn ? qsTr("Apps from Flathub. Each one runs in its own walls; community apps carry a label.")
                                                : qsTr("Apps from Flathub’s checked publishers. Each one runs in its own walls.")
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                Label { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; kind: "checked"; fontSize: 11.5 }
            }

            // ---- today's pick ----
            Rectangle {
                id: heroCard
                visible: page.hero !== null
                width: parent.width
                height: 214
                radius: Look.heroR
                border.width: Look.mono || Look.classic ? 1 : 0
                border.color: page.deep.border
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: page.deep.a }
                    GradientStop { position: 1; color: page.deep.b }
                }
                readonly property real artW: Math.min(320, width * 0.36)
                Column {
                    x: 20; y: 18
                    width: heroCard.width - heroCard.artW - 60
                    spacing: 8
                    Text {
                        text: (qsTr("Today’s pick") + " · " + (page.hero ? page.hero.sectionLabel : "")).toUpperCase()
                        color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Row {
                        spacing: 12
                        Rectangle {
                            width: 46; height: 46
                            radius: Look.square ? 0 : 11
                            color: Look.mono ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.92)
                            AppTile { anchors.centerIn: parent; size: 36; icon: page.hero ? page.hero.icon : ""; appId: page.hero ? page.hero.id : ""; name: page.hero ? page.hero.name : "" }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            Text { text: page.hero ? page.hero.name : ""; color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.Bold }
                            Row {
                                spacing: 5
                                Text { text: page.hero ? page.hero.developer : ""; color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                                PathIcon { visible: page.hero && page.hero.checked; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.checked; size: 12; lineWidth: 2.2; color: page.deep.muted }
                            }
                        }
                    }
                    Text {
                        width: parent.width
                        text: page.hero ? page.hero.summary : ""
                        wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                        color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                    }
                    Row {
                        spacing: 6
                        Repeater {
                            model: page.hero ? page.hero.chips : []
                            delegate: Rectangle {
                                required property var modelData
                                height: 22; width: chipRow.implicitWidth + 16
                                radius: Look.pillR
                                color: Look.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.14)
                                border.width: 1; border.color: Qt.rgba(1, 1, 1, Look.mono ? 1 : 0.28)
                                Row {
                                    id: chipRow
                                    anchors.centerIn: parent
                                    spacing: 5
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[modelData.icon] || ""; size: 12; lineWidth: 2.2; color: page.deep.text }
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.text; color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                                }
                            }
                        }
                    }
                    Row {
                        spacing: 12
                        topPadding: 2
                        Rectangle {
                            id: heroButton
                            readonly property var job: page.hero ? Store.jobs[page.hero.id] : undefined
                            height: 32; width: heroLabel.implicitWidth + 32
                            radius: Look.square ? 0 : 7
                            color: Look.mono ? "#FFFFFF" : (heroMouse.pressed ? Qt.rgba(1, 1, 1, 0.8) : "#FFFFFF")
                            border.width: Look.mono ? 1 : 0; border.color: "#000000"
                            Text {
                                id: heroLabel
                                anchors.centerIn: parent
                                text: !page.hero ? "" : heroButton.job ? qsTr("Installing · %1%").arg(heroButton.job.progress)
                                      : page.hero.installed ? qsTr("Open") : qsTr("Install · %1").arg(page.hero.size)
                                color: Look.mono ? "#000000" : page.deep.a; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            MouseArea {
                                id: heroMouse
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                enabled: !heroButton.job
                                onClicked: {
                                    const h = page.hero
                                    if (h.installed) { Store.launch(h.id); return }
                                    win.whenDownloading(h.name, h.size, () => win.install(Store.app(h.id)))
                                }
                            }
                            Accessible.role: Accessible.Button
                            Accessible.name: heroLabel.text
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: page.hero && page.hero.community ? qsTr("For everyone here · asks the administrator") : qsTr("For everyone here · no password")
                            color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
                // Its picture, framed
                Rectangle {
                    anchors.right: parent.right; anchors.rightMargin: 20
                    anchors.verticalCenter: parent.verticalCenter
                    width: heroCard.artW; height: heroCard.height - 40
                    radius: Look.square ? 0 : 8
                    color: Look.dark ? "#1E1E21" : (Look.unix ? "#D3D6DE" : "#FFFFFF")
                    border.width: Look.mono || Look.classic ? 1 : 0
                    border.color: Look.mono ? "#000000" : Look.cardBorder
                    clip: true
                    Shot {
                        anchors.fill: parent; anchors.margins: 6
                        source: page.hero ? page.hero.shot : ""
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Screenshot of %1, open it").arg(page.hero ? page.hero.name : "")
                    Accessible.onPressAction: win.openApp(page.hero.id)
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.openApp(page.hero.id) }
                }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Featured: %1, open it").arg(page.hero ? page.hero.name : "")
                Accessible.onPressAction: win.openApp(page.hero.id)
                MouseArea { anchors.fill: parent; z: -1; cursorShape: Qt.PointingHandCursor; onClicked: win.openApp(page.hero.id) }
            }

            // ---- categories ----
            Text { text: qsTr("Categories"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Row {
                id: cats
                width: parent.width
                spacing: 8
                readonly property real tileW: (width - spacing * 7) / 8
                Repeater {
                    model: Store.sections
                    delegate: Rectangle {
                        id: catTile
                        required property var modelData
                        readonly property var wash: Look.heroOf(modelData.hue)
                        width: cats.tileW; height: 66
                        radius: Look.ir
                        border.width: 1; border.color: wash.border
                        gradient: Gradient {
                            GradientStop { position: 0; color: catMouse.containsMouse && !Look.mono ? Qt.darker(catTile.wash.a, 1.04) : catTile.wash.a }
                            GradientStop { position: 1; color: catTile.wash.b }
                        }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 10
                            width: 24; height: 24
                            radius: Look.square ? 0 : 6
                            color: Look.mono ? "transparent" : (Look.dark ? Look.rgba(modelData.hue, 0.3) : Look.mix(modelData.hue, "#FFFFFF", 0.82))
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            PathIcon { anchors.centerIn: parent; path: Look.icons[modelData.icon]; size: 14; lineWidth: 2.2; color: Look.mono ? Look.ink : catTile.wash.ink }
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                            width: parent.width - 6; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                            text: modelData.label
                            color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                        }
                        MouseArea { id: catMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.go("section", modelData.key) }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.label
                    }
                }
            }

            // ---- new and updated ----
            Text { text: qsTr("New and updated"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Grid {
                id: grid
                width: parent.width
                columns: 3
                columnSpacing: 10; rowSpacing: 10
                readonly property real cardW: (width - columnSpacing * (columns - 1)) / columns
                Repeater {
                    model: (page.home.fresh || []).slice(0, 6)
                    delegate: AppCard {
                        required property var modelData
                        width: grid.cardW
                        app: modelData
                        onOpen: win.openApp(modelData.id)
                    }
                }
            }

            // ---- where other software goes ----
            Row {
                width: parent.width
                spacing: 10
                Repeater {
                    model: [
                        { fx: "containers", title: qsTr("Compilers, pip and npm"), text: qsTr("Terminal tools go in a Linux box in Lockers, not in the store."), button: qsTr("Open Lockers"), act: "lockers" },
                        { fx: "installer", title: qsTr("A .deb, .rpm or AppImage?"), text: qsTr("Open it: Zirah offers the store’s walled copy first, else a Linux box."), button: qsTr("How it works"), act: "how" }
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        width: (col.width - 10) / 2; height: 84
                        radius: Look.ir
                        color: Look.card
                        border.width: 1; border.color: Look.cardBorder
                        FxIcon { id: wayIcon; x: 12; anchors.verticalCenter: parent.verticalCenter; iconId: modelData.fx; size: 36 }
                        Column {
                            anchors.left: wayIcon.right; anchors.leftMargin: 12
                            anchors.right: wayButton.left; anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.title; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; text: modelData.text; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        PushButton {
                            id: wayButton
                            anchors.right: parent.right; anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.button
                            fontSize: 12.5
                            onClicked: {
                                if (modelData.act === "lockers") Store.startProgram("zirah-lockers")
                                else win.ask(qsTr("Apps from websites"),
                                             qsTr("Open a .deb, .rpm or AppImage file and the Installer looks it up here first. If the store has the same app, it offers this walled copy. If not, the app goes into your Debian apps box (an .rpm into a Fedora box): a Linux box from Lockers that sees only your visible folders. Packages that need the system itself, such as drivers, are refused, with the other way."),
                                             qsTr("Got it"), () => {}, { danger: false, cancel: qsTr("Close") })
                            }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
