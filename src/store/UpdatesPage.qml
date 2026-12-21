import QtQuick
import Zirah.Ui
import Zirah.Store

// Updates, and going back, as on the board: the week's updates on a deep
// card with the switch for updating by themselves, what waits (a metered
// network, or updates switched off), and what was updated lately, each with
// Go back to the version before.
Item {
    id: page
    readonly property var t: Theme.t
    readonly property var info: Store.revision >= 0 ? Store.updatesPage() : ({})
    readonly property var deep: Look.deepOf("#047857")
    readonly property var updatingAll: Store.jobs["*updates"]

    function askGoBack(row) {
        win.ask(qsTr("Go back to %1 %2?").arg(row.name).arg(row.from),
                qsTr("Zirah gets %1 again from Flathub and keeps %2 at %1 until you let it update. Its data stays where it is; if %3 saved it in a new way, %1 may not open the newest.").arg(row.from).arg(row.name).arg(row.to),
                qsTr("Go back"), () => Store.goBack(row.id), { danger: false })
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
            spacing: 14

            Column {
                spacing: 2
                Text { text: qsTr("Updates"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold }
                Text {
                    text: page.info.autoUpdate ? qsTr("Apps update by themselves in the background. Any update can be undone.")
                                               : qsTr("Updates wait here until you start them. Any update can be undone.")
                    color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }

            // ---- the week ----
            Rectangle {
                width: parent.width; height: 120
                radius: Look.heroR
                border.width: Look.mono || Look.classic ? 1 : 0; border.color: page.deep.border
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: page.deep.a }
                    GradientStop { position: 1; color: page.deep.b }
                }
                Column {
                    x: 18; anchors.verticalCenter: parent.verticalCenter
                    width: 220
                    spacing: 3
                    Text { text: qsTr("This week").toUpperCase(); color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text { text: page.info.week === 1 ? qsTr("1 update") : qsTr("%1 updates").arg(page.info.week); color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(25); font.weight: Font.Bold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.info.week > 0 ? qsTr("All in the background, while apps were closed. Nothing to restart.") : qsTr("Nothing new this week.")
                        color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Row {
                    id: chart
                    x: 260
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 14
                    spacing: 9
                    readonly property real barW: Math.max(26, Math.min(36, (parent.width - 260 - 250) / 7 - 9))
                    Repeater {
                        model: page.info.bars
                        delegate: Column {
                            required property var modelData
                            anchors.bottom: parent.bottom
                            spacing: 3
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.n; color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                            Rectangle {
                                width: chart.barW
                                height: modelData.n > 0 ? 10 + 46 * modelData.n / Math.max(1, page.info.most) : 3
                                radius: Look.square ? 0 : 3
                                color: modelData.n > 0 ? (Look.mono ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.88)) : Qt.rgba(1, 1, 1, 0.25)
                                border.width: Look.mono && modelData.n > 0 ? 1 : 0; border.color: "#FFFFFF"
                            }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.d; color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                    }
                }
                Column {
                    anchors.right: parent.right; anchors.rightMargin: 18
                    anchors.verticalCenter: parent.verticalCenter
                    width: 200
                    spacing: 6
                    Row {
                        spacing: 8
                        Toggle {
                            anchors.verticalCenter: parent.verticalCenter
                            checked: page.info.autoUpdate
                            name: qsTr("Update by themselves")
                            enabled: !Store.jobs["*autoupdate"]
                            onToggled: (on) => Store.setAutoUpdate(on)
                        }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("By themselves"); color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.info.autoUpdate ? qsTr("Next look: %1. Each app keeps its own pace.").arg(page.info.next || qsTr("soon"))
                                                   : qsTr("Off: Zirah still looks for updates, and lists them here.")
                        color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }

            // ---- what waits ----
            Rectangle {
                readonly property var w: page.info.waiting || ({})
                visible: (w.count || 0) > 0
                width: parent.width; height: 52
                radius: Look.ir
                color: Look.tone("warn").soft
                border.width: 1; border.color: Look.mono ? Look.ink : Look.rgba(Look.tone("warn").fill, 0.45)
                PathIcon { x: 14; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.gauge; size: 18; lineWidth: 2.2; color: Look.tone("warn").ink }
                Text {
                    x: 42; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - waitButton.width - 30
                    elide: Text.ElideRight
                    textFormat: Text.StyledText
                    readonly property var w: parent.w
                    text: "<b>" + ((w.count || 0) === 1 ? qsTr("1 update waits (%1):") : qsTr("%1 updates wait (%2):").arg(w.count).arg("%1")).arg(w.bytesText || "") + "</b> " +
                          (w.metered ? qsTr("%1 is metered. They start on a network that isn’t.").arg(w.network || qsTr("This network"))
                                     : w.off ? qsTr("updating by themselves is off.") : w.battery ? qsTr("they go in when you plug the computer in.") : qsTr("they go in at the next look."))
                    color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                PushButton {
                    id: waitButton
                    anchors.right: parent.right; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: page.updatingAll ? qsTr("Updating · %1%").arg(page.updatingAll.progress) : qsTr("Update now")
                    enabled: !page.updatingAll
                    onClicked: {
                        const w = page.info.waiting
                        if (w.metered) win.ask(qsTr("%1 is metered").arg(w.network || qsTr("This network")), qsTr("Download %1 of updates anyway?").arg(w.bytesText),
                                               qsTr("Download"), () => Store.updateApps([]), { danger: false, cancel: qsTr("Not now") })
                        else Store.updateApps([])
                    }
                }
            }

            // ---- apps kept at a version ----
            Repeater {
                model: (page.info.pending || []).filter(p => p.held)
                delegate: Rectangle {
                    required property var modelData
                    width: col.width; height: 48
                    radius: Look.ir
                    color: Look.card
                    border.width: 1; border.color: Look.cardBorder
                    AppTile { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 28; icon: modelData.icon || ""; appId: modelData.id; name: modelData.name }
                    Text {
                        x: 54; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 200; elide: Text.ElideRight
                        text: qsTr("%1 is kept at %2, where you went back. %3 is waiting.").arg(modelData.name).arg(modelData.heldVersion || modelData.from).arg(modelData.to || qsTr("A newer version"))
                        color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    PushButton {
                        anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Let it update")
                        enabled: !Store.jobs[modelData.id]
                        onClicked: Store.release(modelData.id)
                    }
                }
            }

            // ---- updated lately ----
            Rectangle {
                width: parent.width
                height: recentCol.implicitHeight
                radius: Look.ir
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                clip: true
                Column {
                    id: recentCol
                    width: parent.width
                    Item {
                        width: parent.width; height: 38
                        Text { x: 14; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Updated lately"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    }
                    Text {
                        visible: (page.info.recent || []).length === 0
                        width: parent.width; height: 60
                        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                        text: qsTr("No updates yet. They show here, each with a way back.")
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Repeater {
                        model: page.info.recent || []
                        delegate: Item {
                            id: rrow
                            required property var modelData
                            required property int index
                            readonly property var job: Store.jobs[modelData.id]
                            width: recentCol.width; height: 54
                            Rectangle { width: parent.width; height: 1; color: Look.line }
                            Rectangle { anchors.fill: parent; anchors.topMargin: 1; color: rrow.index === 0 && modelData.canGoBack ? Look.accentSoft : "transparent" }
                            AppTile { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 30; icon: modelData.icon || ""; appId: modelData.id; name: modelData.name }
                            Column {
                                x: 56; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width * 0.3 - 56
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.name; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.when; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            Row {
                                x: parent.width * 0.3; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width * 0.15
                                spacing: 6
                                Text { text: modelData.from || "?"; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.arrow; size: 12; lineWidth: 2.2; color: Theme.c.text }
                                Text { text: modelData.to || "?"; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            }
                            Text {
                                x: parent.width * 0.47; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width * 0.53 - backButton.width - 34
                                elide: Text.ElideRight
                                text: rrow.job ? rrow.job.status : (modelData.what || "")
                                color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            PushButton {
                                id: backButton
                                visible: modelData.canGoBack || !!rrow.job
                                anchors.right: parent.right; anchors.rightMargin: 14
                                anchors.verticalCenter: parent.verticalCenter
                                text: rrow.job ? qsTr("Going back · %1%").arg(rrow.job.progress) : qsTr("Go back to %1").arg(modelData.from)
                                fontSize: 12
                                enabled: !rrow.job
                                onClicked: page.askGoBack(modelData)
                            }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
