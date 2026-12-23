import QtQuick
import Zirah.Ui
import Zirah.Downloads

// The chosen download: its pieces and their speeds, where it came from and
// goes, its checksum, what a restart does to it; or, when its checksum
// didn't match, what that means and what can be done. Another app's download
// shows that app first, and says plainly that the app does the transfer. It
// fills the details panel at the window's right.
Rectangle {
    id: panel
    property var d: Downloads.selected
    property var toneColor: function (t) { return Theme.c.text }
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool has: d && d.id !== undefined
    // A button here runs its command through the window's list (Main.qml's run)
    signal chosen(string id)
    // Keep it anyway…: the question under the checksum's warning, for this download only
    // (choosing another one, or the file matching after all, takes it away)
    property bool keepAsked: false
    readonly property var shownId: has ? d.id : ""
    onShownIdChanged: keepAsked = false
    function askKeep() { keepAsked = true }
    // Check with a Checksum…: the field for one
    function focusChecksum() { sumField.input.forceActiveFocus() }
    // On its own floating panel, which paints it
    color: "transparent"

    Text {
        visible: !panel.has
        anchors.centerIn: parent
        width: parent.width - 40
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: qsTr("Downloads you add, and big ones from Firefox and other apps, show here.")
        color: panel.c.muted
        font.family: panel.t.font; font.pixelSize: Theme.fs(12.5)
    }

    Flickable {
        id: flick
        visible: panel.has
        anchors.fill: parent
        anchors.leftMargin: 17; anchors.rightMargin: 16; anchors.topMargin: 16
        contentHeight: col.implicitHeight + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            width: flick.width
            spacing: 14

            Row {
                spacing: 12
                width: parent.width
                FileTile { kind: panel.has ? panel.d.kind : "other"; size: 44 }
                Column {
                    width: parent.width - 56
                    spacing: 3
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        width: parent.width
                        text: panel.has ? panel.d.name : ""
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        color: panel.c.text
                        font.family: panel.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        text: panel.has ? panel.d.line : ""
                        wrapMode: Text.WordWrap
                        color: panel.toneColor(panel.has ? panel.d.lineTone : "muted")
                        font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // ---- Another app's download: the app, its home, and who does what ----
            Rectangle {
                visible: panel.has && panel.d.watched === true
                width: parent.width
                height: visible ? appCol.implicitHeight + 24 : 0
                radius: panel.c.itemRadius
                readonly property color hue: panel.c.mono ? panel.c.text : (panel.has && panel.d.appBadge ? panel.d.appHue : panel.c.accent)
                color: panel.c.mono ? panel.c.bg : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, Theme.dark ? 0.16 : 0.07)
                border.width: panel.c.mono ? 2 : 1
                border.color: panel.c.mono ? panel.c.text : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, 0.35)
                Column {
                    id: appCol
                    x: 12; y: 12
                    width: parent.width - 24
                    spacing: 9
                    Row {
                        spacing: 11
                        width: parent.width
                        AppIcon {
                            size: 38
                            appId: panel.has ? (panel.d.appName || "") : ""
                            icon: panel.has ? (panel.d.appIcon || "") : ""
                            badge: panel.has ? (panel.d.appBadge || "") : ""
                            badgeColor: panel.has && panel.d.appHue ? panel.d.appHue : "#64748B"
                        }
                        Column {
                            width: parent.width - 49
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: panel.has ? (panel.d.appName || "") : ""
                                color: panel.c.text
                                font.family: panel.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: panel.has ? (panel.d.appHome || "") : ""
                                color: panel.c.muted
                                font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: panel.has ? (panel.d.appNote || "") : ""
                        color: panel.c.text
                        lineHeight: 1.25
                        font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }

            // ---- The checksum didn't match ----
            Rectangle {
                visible: panel.has && panel.d.mismatch
                width: parent.width
                height: mismatchCol.implicitHeight + 24
                radius: panel.c.itemRadius
                color: panel.c.mono ? panel.c.bg : Qt.rgba(Qt.color(panel.c.bad).r, Qt.color(panel.c.bad).g, Qt.color(panel.c.bad).b, 0.08)
                border.width: panel.c.mono ? 2 : 1
                border.color: panel.c.mono ? panel.c.text : Qt.rgba(Qt.color(panel.c.bad).r, Qt.color(panel.c.bad).g, Qt.color(panel.c.bad).b, 0.4)
                Column {
                    id: mismatchCol
                    x: 12; y: 12
                    width: parent.width - 24
                    spacing: 8
                    Row {
                        spacing: 8
                        Glyph { name: "shield"; size: 18; lineWidth: 2.2; color: panel.toneColor("bad") }
                        Text {
                            width: mismatchCol.width - 26
                            wrapMode: Text.WordWrap
                            text: qsTr("This isn’t the file the site described")
                            color: panel.toneColor("bad")
                            font.family: panel.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: qsTr("The checksum %1 published doesn’t match what arrived. It may have been damaged on the way, or changed by someone. Zirah keeps it locked: it can’t be opened or run until you decide.").arg(panel.has ? panel.d.site : "")
                        color: panel.c.text
                        lineHeight: 1.3
                        font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
            Column {
                visible: panel.has && panel.d.mismatch
                width: parent.width
                spacing: 4
                Text { text: panel.has ? panel.d.sumFrom : ""; color: panel.c.muted; width: parent.width; wrapMode: Text.WordWrap; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5) }
                Text { text: panel.has ? panel.d.expected : ""; color: panel.c.text; font.family: panel.t.monoFont; font.pixelSize: Theme.fs(12) }
                Item { width: 1; height: 4 }
                Text { text: qsTr("Arrived"); color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5) }
                Text { text: panel.has ? panel.d.got : ""; color: panel.toneColor("bad"); font.family: panel.t.monoFont; font.pixelSize: Theme.fs(12) }
            }
            Row {
                visible: panel.has && panel.d.mismatch
                spacing: 8
                PushButton { property string command: "retry"; visible: panel.has && panel.d.canRetry; text: qsTr("Download again"); primary: true; onClicked: panel.chosen(command) }
                PushButton { property string command: "deleteFile"; text: qsTr("Delete"); primary: panel.has && !panel.d.canRetry; onClicked: panel.chosen(command) }
            }
            Text {
                visible: panel.has && panel.d.mismatch
                width: parent.width
                wrapMode: Text.WordWrap
                text: panel.has && !panel.d.canRetry
                      ? qsTr("To try again, download it again in %1. If it still doesn’t match, the site’s own copy or its checksum is wrong.").arg(panel.d.appName || "")
                      : qsTr("Download again fetches every piece fresh. If it still doesn’t match, the site’s own copy or its checksum is wrong.")
                color: panel.c.muted
                font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Text {
                property string command: "keepAnyway"
                visible: panel.has && panel.d.mismatch
                text: qsTr("Keep it anyway…")
                color: panel.c.mono ? panel.c.text : panel.c.accent
                font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); font.underline: true
                Accessible.role: Accessible.Button
                Accessible.name: text
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.chosen(parent.command) }
            }
            Rectangle {
                id: keepConfirm
                visible: panel.keepAsked && panel.has && panel.d.mismatch
                width: parent.width
                height: keepCol.implicitHeight + 20
                radius: panel.c.itemRadius
                color: panel.c.card; border.width: 1; border.color: panel.c.cardBorder
                Column {
                    id: keepCol
                    x: 10; y: 10; width: parent.width - 20; spacing: 8
                    Text {
                        width: parent.width; wrapMode: Text.WordWrap
                        text: qsTr("Keep a file that isn’t what the site described? Only if you know why it’s different.")
                        color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Row {
                        spacing: 8
                        PushButton { text: qsTr("Keep it"); danger: true; onClicked: { panel.keepAsked = false; Downloads.keepAnyway(panel.d.id) } }
                        PushButton { text: qsTr("Cancel"); onClicked: panel.keepAsked = false }
                    }
                }
            }

            // ---- Stopped ----
            Row {
                visible: panel.has && panel.d.failed
                spacing: 8
                PushButton { property string command: "retry"; visible: panel.has && panel.d.canRetry; text: qsTr("Try again"); primary: true; onClicked: panel.chosen(command) }
                PushButton { property string command: "remove"; text: qsTr("Remove"); onClicked: panel.chosen(command) }
            }

            // ---- Pieces ----
            Column {
                visible: panel.has && panel.d.showLanes
                width: parent.width
                spacing: 6
                Item {
                    width: parent.width; height: piecesTitle.implicitHeight
                    Text { id: piecesTitle; text: qsTr("Pieces"); color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text { anchors.right: parent.right; text: panel.has ? panel.d.lanesTitle : ""; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
                }
                Repeater {
                    model: panel.has ? panel.d.lanes.length : 0
                    delegate: Item {
                        required property int index
                        readonly property var modelData: panel.d.lanes[index] || ({ fraction: 0, speed: "" })
                        width: col.width; height: 14
                        Text { id: num; width: 14; text: index + 1; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5); anchors.verticalCenter: parent.verticalCenter }
                        Lanes {
                            anchors.left: num.right; anchors.leftMargin: 8
                            anchors.right: speedText.left; anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            barHeight: 8
                            fractions: [modelData.fraction]
                            fill: panel.toneColor("runFill")
                        }
                        Text { id: speedText; anchors.right: parent.right; width: 76; horizontalAlignment: Text.AlignRight; text: modelData.speed; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5); anchors.verticalCenter: parent.verticalCenter }
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: panel.has ? panel.d.piecesNote : ""
                    color: panel.c.muted
                    lineHeight: 1.25
                    font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Rectangle {
                visible: panel.has && panel.d.waitNote !== ""
                width: parent.width
                height: waitText.implicitHeight + 16
                radius: panel.c.itemRadius
                color: panel.c.mono ? panel.c.bg : Qt.rgba(Qt.color(panel.c.warn).r, Qt.color(panel.c.warn).g, Qt.color(panel.c.warn).b, 0.12)
                border.width: panel.c.mono ? 2 : 1
                border.color: panel.c.mono ? panel.c.text : Qt.rgba(Qt.color(panel.c.warn).r, Qt.color(panel.c.warn).g, Qt.color(panel.c.warn).b, 0.45)
                Text {
                    id: waitText
                    x: 10; y: 8; width: parent.width - 20
                    wrapMode: Text.WordWrap
                    text: panel.has ? panel.d.waitNote : ""
                    color: panel.c.text
                    font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            // ---- Where from, where to, checksum, after a restart ----
            Column {
                width: parent.width
                spacing: 9
                Repeater {
                    model: panel.has ? panel.d.info : []
                    delegate: Row {
                        required property var modelData
                        width: col.width
                        spacing: 10
                        Text { width: 96; text: modelData.k; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
                        Column {
                            width: parent.width - 106
                            spacing: 1
                            Text { width: parent.width; text: modelData.v; wrapMode: Text.WordWrap; color: panel.c.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
                            Text { width: parent.width; visible: text !== ""; text: modelData.sub; wrapMode: Text.WordWrap; color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                }
            }
            // A checksum to check it with
            Column {
                visible: panel.has && panel.d.needsChecksum
                width: parent.width
                spacing: 6
                Text { text: qsTr("Have a checksum for it?"); color: panel.c.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5) }
                Row {
                    spacing: 6
                    width: parent.width
                    Field {
                        id: sumField
                        width: parent.width - checkButton.width - 6
                        mono: true
                        placeholder: qsTr("SHA-256 or SHA-512")
                        name: qsTr("Checksum")
                        onAccepted: checkButton.clicked()
                    }
                    PushButton {
                        id: checkButton
                        text: qsTr("Check")
                        enabled: sumField.text.trim() !== ""
                        onClicked: { Downloads.setChecksum(panel.d.id, sumField.text); sumField.text = "" }
                    }
                }
            }

            Flow {
                width: parent.width
                spacing: 8
                PushButton { property string command: "pause"; visible: panel.has && panel.d.canPause; text: qsTr("Pause"); onClicked: panel.chosen(command) }
                PushButton { property string command: "resume"; visible: panel.has && panel.d.canResume; text: qsTr("Resume"); primary: true; onClicked: panel.chosen(command) }
                PushButton { property string command: "openFile"; visible: panel.has && panel.d.done; text: qsTr("Open"); primary: true; onClicked: panel.chosen(command) }
                PushButton { property string command: "showInFiles"; visible: panel.has && (panel.d.done || panel.d.watchingNow); text: qsTr("Show in Files"); onClicked: panel.chosen(command) }
                PushButton { property string command: "cancel"; visible: panel.has && (panel.d.canPause || panel.d.canResume); text: qsTr("Cancel"); onClicked: panel.chosen(command) }
                PushButton { property string command: "remove"; visible: panel.has && panel.d.done; text: qsTr("Remove from list"); onClicked: panel.chosen(command) }
                PushButton { property string command: "copyLink"; visible: panel.has && panel.d.hasLink; text: qsTr("Copy link"); onClicked: panel.chosen(command) }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
}
