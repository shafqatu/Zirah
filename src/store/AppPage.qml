import QtQuick
import Zirah.Ui
import Zirah.Store

// An app's page, as on the board: its name, maker and labels, Install (or
// Open, Update, Remove), its pictures, what it can reach drawn as its walls
// from the permissions Flathub lists, its details (size with the shared
// runtime, version, licence, who it installs for, updates), and below: what
// it is, what's new, and everything it asks for.
Item {
    id: page
    property string appId: ""
    readonly property var t: Theme.t
    readonly property var app: Store.revision >= 0 ? Store.app(appId) : ({})
    readonly property var walls: app.walls || ({ items: [] })
    readonly property var job: Store.jobs[appId]
    readonly property string crumb: {
        const tr = win.trail
        if (!tr.length) return qsTr("Discover")
        const last = tr[tr.length - 1]
        if (last.page === "section") return Store.sectionInfo(last.sectionKey).label
        return ({ discover: qsTr("Discover"), search: qsTr("Search"), installed: qsTr("Installed"), updates: qsTr("Updates"), settings: qsTr("Settings") })[last.page] || qsTr("Back")
    }

    Text {
        anchors.centerIn: parent
        visible: !page.app.id
        text: qsTr("This app isn’t in the list of apps. It may be a community app (Settings) or no longer on Flathub.")
        width: Math.min(420, parent.width - 40); wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(13)
    }

    Flickable {
        id: flick
        anchors.fill: parent
        visible: !!page.app.id
        contentHeight: col.implicitHeight + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 22; y: 14
            width: flick.width - 44
            spacing: 14

            // ---- the way back ----
            Row {
                spacing: 4
                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.back; size: 13; lineWidth: 2.4; color: Look.accent }
                Text {
                    id: backLink
                    text: page.crumb
                    color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Button; Accessible.name: qsTr("Back to %1").arg(page.crumb)
                    MouseArea { id: backMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.back() }
                    HoverTip { target: backLink; hovered: backMouse.containsMouse; text: qsTr("Back") + " (Alt+Left)" }
                }
            }

            // ---- name, maker, labels, the button ----
            Item {
                width: parent.width; height: 76
                Rectangle {
                    id: bigIcon
                    width: 72; height: 72
                    radius: Look.square ? 0 : 16
                    readonly property var wash: Look.heroOf(page.app.hue || "#0284C7")
                    color: Look.mono ? "#FFFFFF" : wash.a
                    border.width: 1; border.color: Look.mono ? Look.ink : wash.border
                    AppTile { anchors.centerIn: parent; size: 52; icon: page.app.icon || ""; appId: page.appId; name: page.app.name || "" }
                }
                Column {
                    anchors.left: bigIcon.right; anchors.leftMargin: 16
                    anchors.right: action.left; anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5
                    Text { width: parent.width; elide: Text.ElideRight; text: page.app.name || ""; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold }
                    Row {
                        spacing: 8
                        Text { anchors.verticalCenter: parent.verticalCenter; text: page.app.developer || ""; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                        Label { anchors.verticalCenter: parent.verticalCenter; kind: page.app.checked ? "checked" : "community"; fontSize: 10.5 }
                    }
                    Row {
                        spacing: 10
                        Label { visible: !!page.app.proprietary; anchors.verticalCenter: parent.verticalCenter; kind: "prop"; fontSize: 10.5 }
                        Stars { anchors.verticalCenter: parent.verticalCenter; rating: page.app.rating || ""; reviews: page.app.reviews || 0; full: true; fontSize: 12 }
                    }
                }
                Column {
                    id: action
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    // Lent to a child, or without new apps (src/lend): why there's no Install
                    NoInstalls {
                        anchors.right: parent.right
                        visible: !page.job && !page.app.installed && Store.noInstalls
                        width: Math.min(implicitWidth, page.width * 0.45)
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 8
                        visible: !page.job && (!!page.app.installed || !Store.noInstalls)
                        PushButton {
                            // (a borrower removes only their own: src/lend)
                            visible: !!page.app.installed && (!Store.lent || !!page.app.mine)
                            text: qsTr("Remove…")
                            property string command: "remove"
                            onClicked: win.run(command)
                        }
                        PushButton {
                            visible: !!page.app.installed && !!page.app.updateAvailable
                            text: page.app.held ? qsTr("Update from %1").arg(page.app.heldVersion) : qsTr("Update")
                            property string command: "update"
                            onClicked: win.run(command)
                        }
                        PushButton {
                            primary: true
                            text: page.app.installed ? qsTr("Open") : qsTr("Install")
                            // (while lent: checked apps only, into the borrower's space)
                            enabled: !!page.app.installed || !Store.lent || !page.app.community
                            property string command: page.app.installed ? "open" : "install"
                            onClicked: win.run(command)
                        }
                    }
                    Column {
                        visible: !!page.job
                        width: 220
                        spacing: 5
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignRight; elide: Text.ElideLeft
                            text: !page.job ? "" : (({ install: qsTr("Installing"), remove: qsTr("Removing"), update: qsTr("Updating"), goback: qsTr("Going back"), release: qsTr("Updating") })[page.job.kind] || "") + " · " + page.job.progress + "%"
                            color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                        ProgressLine { width: parent.width; value: page.job ? page.job.progress : 0 }
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignRight; elide: Text.ElideLeft
                            text: page.job ? page.job.status : ""
                            color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Text {
                        anchors.right: parent.right
                        visible: !page.job && (!!page.app.installed || !Store.noInstalls)
                        text: page.app.installed && Store.lent && page.app.mine ? qsTr("In %1’s space · %2").arg(Lend.name).arg(page.app.installedVersion || "")
                              : page.app.installed ? (page.app.held ? qsTr("Kept at %1 · you went back").arg(page.app.heldVersion) : qsTr("Installed for everyone · %1").arg(page.app.installedVersion || ""))
                              // While lent (src/lend): into the borrower's own space, and only checked apps
                              : Store.lent && page.app.community ? qsTr("Only checked apps while this computer is lent")
                              : Store.lent ? qsTr("Into %1’s space only · %2").arg(Lend.name).arg(page.app.sizeLine || page.app.size)
                              : page.app.community ? qsTr("For everyone here · asks the administrator · %1").arg(page.app.sizeLine || page.app.size)
                              : qsTr("For everyone here · no password · %1").arg(page.app.sizeLine || page.app.size)
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }

            // ---- it won't open on Zirah ----
            Rectangle {
                visible: !!page.app.x11Only
                width: parent.width; height: x11Text.implicitHeight + 20
                radius: Look.ir
                color: Look.tone("warn").soft
                border.width: 1; border.color: Look.mono ? Look.ink : Look.rgba(Look.tone("warn").fill, 0.5)
                Text {
                    id: x11Text
                    x: 12; y: 10; width: parent.width - 24; wrapMode: Text.Wrap
                    text: qsTr("This app only draws its windows the old X11 way, which Zirah doesn’t run (it keeps apps from watching each other). It would install, but not open.")
                    color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            // ---- its pictures ----
            Row {
                id: shots
                width: parent.width
                spacing: 12
                visible: (page.app.thumbs || []).length > 0
                readonly property real shotW: (width - spacing * 2) / 3
                Repeater {
                    model: (page.app.thumbs || []).slice(0, 3)
                    delegate: Rectangle {
                        id: shot
                        required property var modelData
                        required property int index
                        width: shots.shotW; height: Math.round(shots.shotW * 0.52)
                        radius: Look.ir
                        color: Look.mono ? "#FFFFFF" : (Look.dark ? "#1E1E21" : (Look.unix ? "#C3C7D2" : (Look.gray ? "#EEEEEE" : "#EEF2F7")))
                        border.width: 1; border.color: Look.cardBorder
                        Shot { anchors.fill: parent; anchors.margins: 6; source: modelData }
                        Accessible.role: Accessible.Button; Accessible.name: qsTr("Screenshot %1, larger").arg(index + 1)
                        MouseArea { id: shotMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: viewer.open((page.app.shots || [])[index] || modelData) }
                        HoverTip { target: shot; hovered: shotMouse.containsMouse; text: shot.Accessible.name }
                    }
                }
            }

            // ---- walls and details ----
            Row {
                width: parent.width
                spacing: 12
                Rectangle {
                    id: wallsCard
                    width: parent.width - detailsCard.width - 12
                    height: Math.max(detailsCard.height, 360)
                    radius: Look.ir
                    color: Look.card
                    border.width: 1; border.color: Look.cardBorder
                    Row {
                        x: 14; y: 12
                        spacing: 8
                        Text { id: wallsTitle; text: qsTr("What %1 can reach").arg(page.app.name || ""); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text { anchors.baseline: wallsTitle.baseline; text: qsTr("Its walls, as Flathub lists them"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    WallsDrawing {
                        x: 14; y: 42
                        width: parent.width - 28; height: parent.height - 56
                        items: page.walls.items || []
                        appName: page.app.name || ""
                        icon: page.app.icon || ""
                        appId: page.appId
                        opened: !!page.walls.opened
                    }
                }
                Rectangle {
                    id: detailsCard
                    width: 232
                    height: detailsCol.implicitHeight + 28
                    radius: Look.ir
                    color: Look.card
                    border.width: 1; border.color: Look.cardBorder
                    Column {
                        id: detailsCol
                        x: 14; y: 12
                        width: parent.width - 28
                        spacing: 8
                        Text { text: qsTr("Details"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Repeater {
                            model: [
                                { k: qsTr("Size"), v: page.app.sizeText || "", s: page.app.runtimeText || "" },
                                { k: qsTr("Version"), v: [page.app.installed ? page.app.installedVersion : page.app.version, page.app.installed ? "" : page.app.versionDate].filter(x => !!x).join(" · "), s: page.app.installed && page.app.version && page.app.version !== page.app.installedVersion ? qsTr("%1 on Flathub").arg(page.app.version) : "" },
                                { k: qsTr("Licence"), v: page.app.proprietary ? qsTr("Proprietary") : qsTr("Open source (%1)").arg(page.app.license || "?"), s: page.app.proprietary ? qsTr("Its maker doesn’t share the source code.") : "" },
                                Store.lent && (!page.app.installed || page.app.mine) ? { k: qsTr("Installs for"), v: qsTr("Into %1’s space only").arg(Lend.name), s: qsTr("Nobody else on this computer gets it, and nothing changes for %1.").arg(Lend.ownerFirst) }
                                : { k: qsTr("Installs for"), v: qsTr("Everyone on this computer"), s: page.app.community ? qsTr("Asks the administrator: a community app.") : qsTr("No password: it can’t change the system.") },
                                { k: qsTr("Updates"), v: Store.autoUpdate ? qsTr("By themselves, in the background") : qsTr("When you choose, in Updates"), s: "" }
                            ]
                            delegate: Column {
                                required property var modelData
                                required property int index
                                width: detailsCol.width
                                spacing: 2
                                Rectangle { visible: index > 0; width: parent.width; height: 1; color: Look.line }
                                Item { visible: index > 0; width: 1; height: 4 }
                                Text { text: modelData.k; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.v || "—"; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { visible: modelData.s !== ""; width: parent.width; wrapMode: Text.Wrap; text: modelData.s; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                }
            }

            // ---- what it is ----
            Rectangle {
                width: parent.width
                height: aboutCol.implicitHeight + 26
                visible: (page.app.paragraphs || []).length > 0 || (page.app.releases || []).length > 0
                radius: Look.ir
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                Column {
                    id: aboutCol
                    x: 14; y: 12
                    width: parent.width - 28
                    spacing: 8
                    Text { text: qsTr("About %1").arg(page.app.name || ""); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Repeater {
                        model: (page.app.paragraphs || []).slice(0, 12)
                        delegate: Text {
                            required property string modelData
                            width: aboutCol.width; wrapMode: Text.Wrap
                            text: modelData
                            leftPadding: modelData.startsWith("•") ? 10 : 0
                            color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                        }
                    }
                    Item { width: 1; height: 4; visible: (page.app.releases || []).length > 0 }
                    Text { visible: (page.app.releases || []).length > 0; text: qsTr("What’s new"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Repeater {
                        model: (page.app.releases || []).slice(0, 3)
                        delegate: Column {
                            required property var modelData
                            width: aboutCol.width
                            spacing: 2
                            Text { text: modelData.version + (modelData.when ? " · " + modelData.when : ""); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Text { visible: modelData.text !== ""; width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 4; elide: Text.ElideRight; text: modelData.text; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        }
                    }
                    Item { width: 1; height: 4 }
                    Text { text: qsTr("Everything it asks for"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Flow {
                        width: aboutCol.width
                        spacing: 6
                        Repeater {
                            model: page.walls.all || []
                            delegate: Rectangle {
                                required property var modelData
                                readonly property var tone: Look.tone(({ ok: "ok", ask: "info", open: "warn", no: "none" })[modelData.kind] || "none")
                                height: 26; width: askRow.implicitWidth + 16
                                radius: Look.pillR
                                color: tone.soft
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                Row {
                                    id: askRow
                                    anchors.centerIn: parent
                                    spacing: 6
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[modelData.icon] || Look.icons.apps; size: 12; lineWidth: 2.2; color: parent.parent.tone.ink }
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.label + " · " + modelData.sub; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                                }
                            }
                        }
                    }
                    Text {
                        visible: (page.app.homepage || "") !== ""
                        text: qsTr("Website: %1").arg(page.app.homepage || "")
                        color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                        Accessible.role: Accessible.Button; Accessible.name: qsTr("Open the website")
                        property string command: "website"
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run("website") }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }

    // A picture, big
    Rectangle {
        id: viewer
        property string source: ""
        function open(s) { source = s; visible = true }
        anchors.fill: parent
        visible: false
        z: 20
        color: Qt.rgba(0, 0, 0, 0.72)
        radius: Theme.t.panelRadius
        Shot { anchors.fill: parent; anchors.margins: 30; source: viewer.source }
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Screenshot, larger. Escape or a click closes it")
        MouseArea { anchors.fill: parent; onClicked: viewer.visible = false }
        Keys.onEscapePressed: viewer.visible = false
    }
}
