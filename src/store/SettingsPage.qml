import QtQuick
import Zirah.Ui
import Zirah.Store

// The store's settings, as on the board: where apps come from (checked
// publishers, always on; community apps behind one switch, which asks for the
// administrator's password), updating by themselves, reviews, the
// Proprietary label, where apps live, and who can install what.
Item {
    id: page
    readonly property var t: Theme.t

    component Shelf: Rectangle {
        id: shelf
        property bool community: false
        property string title: ""
        property string sub: ""
        property string text: ""
        property string foot: ""
        property string footIcon: ""
        property color footInk: Theme.c.muted
        property bool on: true
        property bool locked: false
        signal toggled(bool on)
        readonly property var wash: Look.heroOf(community ? "#B45309" : "#0369A1")
        readonly property var apps: Store.revision >= 0 ? Store.shelf(community) : []
        // (taller when its words need it, as tall as the one beside it: German in a narrow window)
        property real pair: 0
        readonly property real needs: shelfText.y + shelfText.implicitHeight + 10 + footRow.height + 12
        height: Math.max(232, needs, pair)
        radius: Look.ir
        color: community ? Look.card : "transparent"
        gradient: community ? null : washGrad
        Gradient { id: washGrad; GradientStop { position: 0; color: shelf.wash.a } GradientStop { position: 1; color: shelf.wash.b } }
        border.width: community ? 0 : 1
        border.color: shelf.wash.border
        // The community card's dashed edge
        Canvas {
            anchors.fill: parent
            visible: shelf.community
            onPaint: {
                const ctx = getContext("2d"); ctx.reset()
                ctx.strokeStyle = Look.mono ? "#000000" : Look.cardBorder; ctx.lineWidth = 1.5; ctx.setLineDash([5, 4])
                const r = Look.ir
                ctx.beginPath(); ctx.roundedRect(1, 1, width - 2, height - 2, r, r); ctx.stroke()
            }
        }
        Rectangle {
            x: 14; y: 14; width: 28; height: 28; radius: Look.square ? 0 : 7
            color: Look.mono ? "transparent" : (Look.dark ? Look.rgba(shelf.community ? "#B45309" : "#0369A1", 0.3) : Look.mix(shelf.community ? "#B45309" : "#0369A1", "#FFFFFF", 0.85))
            border.width: Look.mono ? 1 : 0; border.color: Look.ink
            PathIcon { anchors.centerIn: parent; path: Look.icons[shelf.community ? "people" : "checked"]; size: 16; lineWidth: 2.2; color: Look.mono ? Look.ink : shelf.wash.ink }
        }
        Column {
            x: 52; y: 13
            width: parent.width - 52 - 64   // (cut short before the switch)
            Text { width: parent.width; elide: Text.ElideRight; text: shelf.title; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideRight; text: shelf.sub; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Toggle {
            anchors.right: parent.right; anchors.rightMargin: 14; y: 16
            checked: shelf.on
            enabled: !shelf.locked
            opacity: shelf.locked ? 0.55 : 1
            name: shelf.title
            onToggled: (v) => shelf.toggled(v)
        }
        // The apps on their shelf, each with its seal
        Row {
            id: shelfRow
            anchors.horizontalCenter: parent.horizontalCenter
            y: 60
            spacing: 34
            opacity: shelf.community && !shelf.on ? 0.45 : 1
            Repeater {
                model: shelf.apps
                delegate: Item {
                    required property var modelData
                    width: 44; height: 44
                    AppTile { anchors.fill: parent; size: 44; icon: modelData.icon || ""; appId: modelData.id || ""; name: modelData.name || "" }
                    Rectangle {
                        x: 32; y: -6; width: 18; height: 18; radius: Look.square ? 0 : 9
                        color: Look.mono ? "#FFFFFF" : (shelf.community ? (Look.dark ? "#78350F" : "#FEF3C7") : (Look.dark ? "#0C4A6E" : "#E0F2FE"))
                        border.width: 1.5; border.color: Look.mono ? "#000000" : (Look.dark ? "#2C2C30" : "#FFFFFF")
                        PathIcon { anchors.centerIn: parent; path: Look.icons[shelf.community ? "people" : "checked"]; size: 11; lineWidth: 2.4; color: shelf.community ? Look.tone("warn").ink : Look.accent }
                    }
                }
            }
        }
        Rectangle {
            x: 18; y: 114; width: parent.width - 36; height: 3
            color: Look.mono ? "#000000" : (Look.dark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.16))
            opacity: shelf.community && !shelf.on ? 0.6 : 1
        }
        Text {
            id: shelfText
            x: 16; y: 128; width: parent.width - 32
            wrapMode: Text.Wrap
            text: shelf.text
            color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
        }
        Row {
            id: footRow
            x: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
            spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[shelf.footIcon] || ""; size: 13; lineWidth: 2.2; color: shelf.footInk }
            Text { width: Math.min(implicitWidth, shelf.width - 32 - 19); elide: Text.ElideRight; text: shelf.foot; color: shelf.footInk; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
    }

    component SettingCard: Rectangle {
        id: sc
        property string title: ""
        property string text: ""
        property string icon: ""
        property string hue: "#64748B"
        property bool hasSwitch: false
        property bool on: false
        property bool busy: false
        property bool pill: false
        signal toggled(bool on)
        // (taller when its words need it, as tall as the one beside it)
        property real pair: 0
        readonly property real needs: scCol.implicitHeight + 26
        height: Math.max(94, needs, pair)
        radius: Look.ir
        color: Look.card
        border.width: 1; border.color: Look.cardBorder
        Rectangle {
            x: 14; y: 14; width: 28; height: 28; radius: Look.square ? 0 : 7
            color: Look.mono ? "transparent" : (Look.dark ? Look.rgba(sc.hue, 0.3) : Look.mix(sc.hue, "#FFFFFF", 0.86))
            border.width: Look.mono ? 1 : 0; border.color: Look.ink
            PathIcon { anchors.centerIn: parent; path: Look.icons[sc.icon]; size: 16; lineWidth: 2.2; color: Look.mono ? Look.ink : (Look.dark ? Look.mix(sc.hue, "#FFFFFF", 0.4) : sc.hue) }
        }
        Column {
            id: scCol
            x: 52; y: 13
            width: parent.width - 52 - (sc.hasSwitch ? 64 : (sc.pill ? 110 : 16))
            spacing: 3
            Text { width: parent.width; elide: Text.ElideRight; text: sc.title; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: sc.text; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1 }
        }
        Toggle {
            visible: sc.hasSwitch
            anchors.right: parent.right; anchors.rightMargin: 14; y: 16
            checked: sc.on
            enabled: !sc.busy
            name: sc.title
            onToggled: (v) => sc.toggled(v)
        }
        Label { visible: sc.pill; anchors.right: parent.right; anchors.rightMargin: 14; y: 16; kind: "prop" }
    }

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
            spacing: 12
            readonly property real half: (width - 12) / 2

            Column {
                spacing: 2
                Text { text: qsTr("Store settings"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold }
                Text { text: qsTr("Where apps come from, and how they keep up to date."); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
            }

            Row {
                spacing: 12
                Shelf {
                    id: checkedShelf
                    width: col.half; pair: communityShelf.needs
                    title: qsTr("Checked publishers"); sub: qsTr("Always on")
                    on: true; locked: true
                    text: qsTr("Flathub has confirmed who publishes these apps. They install for everyone with no password, since their walls keep them from changing the system.")
                    foot: qsTr("No label: checked is the normal case"); footIcon: "check"; footInk: Look.tone("ok").ink
                }
                Shelf {
                    id: communityShelf
                    width: col.half; pair: checkedShelf.needs
                    community: true
                    title: qsTr("Community apps")
                    sub: Store.communityOn ? qsTr("On · shown with a Community label") : qsTr("Off · shown with a Community label")
                    on: Store.communityOn
                    locked: !!Store.jobs["*community"] || Store.lent      // (while lent: the owner's, src/lend)
                    text: qsTr("Anyone can publish these. Flathub checks how each one is built, not who made it. Installing one asks for the administrator’s password.")
                    foot: Store.jobs["*community"] ? Store.jobs["*community"].status : (Store.communityOn ? qsTr("Turning this off asks for the administrator’s password") : qsTr("Turning this on asks for the administrator’s password"))
                    footIcon: "lock"
                    onToggled: (v) => Store.setCommunity(v)
                }
            }

            Row {
                spacing: 12
                SettingCard {
                    id: updateCard
                    width: col.half; pair: reviewsCard.needs
                    title: qsTr("Update apps by themselves"); icon: "refresh"; hue: "#059669"
                    text: qsTr("In the background, a few at a time, and never on a metered network. Any update can be undone in Updates.")
                    hasSwitch: true; on: Store.autoUpdate; busy: !!Store.jobs["*autoupdate"] || Store.lent
                    onToggled: (v) => Store.setAutoUpdate(v)
                }
                SettingCard {
                    id: reviewsCard
                    width: col.half; pair: updateCard.needs
                    title: qsTr("Show reviews"); icon: "star"; hue: "#D97706"
                    text: qsTr("Read from ODRS, the open reviews service, by the app’s name. Writing a review is up to you.")
                    hasSwitch: true; on: Store.showReviews
                    onToggled: (v) => Store.setShowReviews(v)
                }
            }
            Row {
                spacing: 12
                SettingCard {
                    id: proprietaryCard
                    width: col.half; pair: whereCard.needs
                    title: qsTr("Proprietary apps"); icon: "copyright"; hue: "#64748B"
                    text: qsTr("Shown with this label, so you know their source code isn’t shared. Nothing is hidden.")
                    pill: true
                }
                SettingCard {
                    id: whereCard
                    width: col.half; pair: proprietaryCard.needs
                    title: qsTr("Where apps live"); icon: "box"; hue: "#2563EB"
                    text: qsTr("/var/lib/flatpak on the encrypted data disk: one copy for every account, untouched by Zirah’s own updates.")
                }
            }

            // Who can install what
            Rectangle {
                width: parent.width; height: 118
                radius: Look.ir
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                Row {
                    x: 14; y: 12
                    spacing: 8
                    Text { id: whoTitle; text: qsTr("Who can install what"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { anchors.baseline: whoTitle.baseline; text: qsTr("The same on every account"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Row {
                    id: who
                    x: 14; y: 40
                    spacing: 8
                    readonly property real tileW: (parent.width - 28 - 24) / 4
                    Repeater {
                        model: [
                            { fx: "store", title: qsTr("Checked store apps"), who: qsTr("Anyone, no password"), open: true },
                            { fx: "store", title: qsTr("Community apps"), who: qsTr("Administrator"), open: false },
                            { fx: "installer", title: qsTr(".deb and .rpm apps"), who: qsTr("Administrator"), open: false },
                            { fx: "drivers", title: qsTr("Drivers (add-ons)"), who: qsTr("Administrator"), open: false }
                        ]
                        delegate: Rectangle {
                            required property var modelData
                            width: who.tileW; height: 64
                            radius: Look.ir
                            color: modelData.open ? Look.tone("ok").soft : (Look.mono ? "#FFFFFF" : (Look.dark ? Qt.rgba(1, 1, 1, 0.04) : "transparent"))
                            border.width: 1
                            border.color: modelData.open ? (Look.mono ? "#000000" : Look.rgba(Look.tone("ok").fill, 0.5)) : Look.cardBorder
                            FxIcon { id: whoIcon; x: 12; anchors.verticalCenter: parent.verticalCenter; iconId: modelData.fx; size: 28 }
                            Column {
                                anchors.left: whoIcon.right; anchors.leftMargin: 10
                                anchors.right: parent.right; anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.title; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                Row {
                                    spacing: 4
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[modelData.open ? "check" : "lock"]; size: 11; lineWidth: 2.4; color: modelData.open ? Look.tone("ok").ink : Theme.c.text }
                                    Text { text: modelData.who; color: modelData.open ? Look.tone("ok").ink : Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
