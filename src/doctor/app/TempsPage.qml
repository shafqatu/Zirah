import QtQuick
import Zirah.Ui
import Zirah.Doctor

// Temporary files (board DoctorClean, "Temporary files"): only what's older
// than 10 days and open in no app can go; it waits in the Doctor's log first
// (in memory it goes for good, as a restart would take it anyway). The caches
// that make things quick stay, and the page says why.
DocPage {
    id: page
    readonly property bool wide: innerWidth >= 820
    readonly property real total: TempFiles.totalBytes
    readonly property real canGo: TempFiles.canGoBytes
    readonly property real newer: TempFiles.newerBytes
    readonly property real inUse: TempFiles.openBytes

    back: "space"
    backLabel: qsTr("Space", "room on the disk")
    title: !TempFiles.looked ? qsTr("Temporary files")
         : total <= 0 ? qsTr("No temporary files of yours")
         : canGo > 0 ? qsTr("Temporary files: %1, of which %2 can go").arg(Doctor.size(total)).arg(Doctor.size(canGo))
         : qsTr("Temporary files: %1, none old enough to go").arg(Doctor.size(total))
    text: qsTr("Only files older than 10 days that no app has open. Caches that make things quick stay.")
    move: TempFiles.busy ? "reads" : canGo > 0 ? "idea" : "happy"
    tools: [
        PushButton {
            visible: TempFiles.looked
            icon: DoctorLook.icons.refresh
            enabled: !TempFiles.busy && !TempFiles.working
            text: qsTr("Look again")
            onClicked: TempFiles.lookAgain()
        }
    ]

    Component.onCompleted: {
        if (!TempFiles.looked && !TempFiles.busy) TempFiles.lookAgain()
        takeAsk()
    }
    Connections {
        target: TempFiles
        function onChanged() { if (TempFiles.reviewAsked) page.takeAsk() }
    }
    function takeAsk() {
        if (!TempFiles.reviewAsked || !TempFiles.looked || TempFiles.busy) return
        TempFiles.reviewShown()
        openReview()
    }
    function openReview() {
        const rows = TempFiles.review()
        if (rows.length > 0)
            review.show(rows, qsTr("Temporary files older than 10 days that no app has open, pile by pile. Doctor looks once more just before, and leaves any an app has opened since."))
    }

    property ReviewSheet sheet: ReviewSheet {
        id: review
        parent: page
        onChosen: (keys) => TempFiles.remove(keys)
    }

    // ---- small pieces ----
    // What can go: hatched, ringed in the "fine" colour
    component GoBlock: Rectangle {
        radius: DoctorLook.square ? 0 : 4
        color: "transparent"
        border.width: DoctorLook.mono ? 1.5 : 2
        border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.tone("ok").line
        ReviewSheet.Hatch { anchors.fill: parent; anchors.margins: 2 }
    }
    component StayBlock: Rectangle {
        radius: DoctorLook.square ? 0 : 4
        color: DoctorLook.track
        border.width: 1
        border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
    }
    component Small: Text {
        color: DoctorLook.muted
        font.family: Theme.t.font
        font.pixelSize: Theme.fs(11.5)
    }
    component Heading: Text {
        color: DoctorLook.muted
        font.family: Theme.t.font
        font.pixelSize: Theme.fs(11.5)
        font.weight: Font.Bold
        font.letterSpacing: 0.5
        font.capitalization: Font.AllUppercase
        elide: Text.ElideRight
    }

    // ---- while it looks the first time ----
    DocCard {
        visible: !TempFiles.looked
        Row {
            spacing: 10
            StatusIcon {
                anchors.verticalCenter: parent.verticalCenter
                tone: "now"
                size: 22
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Looking at the temporary folders…")
                color: DoctorLook.text
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(13.5)
                font.weight: Font.DemiBold
            }
        }
    }

    // ---- can go, newer, in use: one bar ----
    Row {
        id: split
        visible: TempFiles.looked && page.total > 0
        width: parent.width
        height: 26
        spacing: 3
        readonly property real whole: Math.max(1, page.canGo + page.newer + page.inUse)
        readonly property real room: width - 6
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("%1 can go, %2 is newer, %3 is in use").arg(Doctor.size(page.canGo)).arg(Doctor.size(page.newer)).arg(Doctor.size(page.inUse))
        GoBlock {
            visible: page.canGo > 0
            width: Math.max(90, split.room * page.canGo / split.whole)
            height: parent.height
            Text {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 14
                text: qsTr("%1 can go").arg(Doctor.size(page.canGo))
                elide: Text.ElideRight
                color: DoctorLook.text
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(12)
                font.weight: Font.Bold
            }
        }
        StayBlock {
            visible: page.newer > 0
            width: Math.max(56, split.room * page.newer / split.whole)
            height: parent.height
            Small {
                x: 8
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 10
                elide: Text.ElideRight
                text: qsTr("newer")
            }
        }
        StayBlock {
            visible: page.inUse > 0
            width: Math.max(56, split.room * page.inUse / split.whole)
            height: parent.height
            Small {
                x: 8
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 10
                elide: Text.ElideRight
                text: qsTr("in use")
            }
        }
    }

    Flow {
        visible: TempFiles.looked
        width: parent.width
        spacing: 12

        // ---- where they are, and the ages ----
        DocCard {
            id: main
            width: page.wide ? parent.width - kept.width - 12 : parent.width
            spacing: 0
            readonly property bool roomy: width - 32 >= 560
            Item {
                visible: main.roomy && TempFiles.rows.length > 0
                width: parent.width
                height: visible ? 22 : 0
                Heading { width: parent.width - 62 - 66 - 170 - 36; text: qsTr("Where") }
                Heading { x: parent.width - 170 - 66 - 62 - 24; width: 62; horizontalAlignment: Text.AlignRight; text: qsTr("Size") }
                Heading { x: parent.width - 170 - 66 - 12; width: 66; horizontalAlignment: Text.AlignRight; text: qsTr("Can go") }
                Heading { x: parent.width - 170; width: 170; text: qsTr("Why") }
            }
            Repeater {
                model: TempFiles.rows
                delegate: Item {
                    id: pile
                    required property var modelData
                    width: parent.width
                    height: pileWords.height + 18
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name + ", " + modelData.size + ". " + qsTr("Can go: %1").arg(modelData.canGoText) + ". " + modelData.why
                    Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
                    Column {
                        id: pileWords
                        y: 9
                        width: main.roomy ? parent.width - 62 - 66 - 170 - 36 : parent.width - 140
                        spacing: 1
                        Text {
                            width: parent.width
                            text: pile.modelData.name
                            wrapMode: Text.Wrap
                            color: DoctorLook.text
                            font.family: Theme.t.font
                            font.pixelSize: Theme.fs(13)
                            font.weight: Font.DemiBold
                        }
                        Small {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: pile.modelData.detail
                        }
                        Small {
                            visible: !main.roomy
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: pile.modelData.why
                        }
                    }
                    Text {
                        x: main.roomy ? parent.width - 170 - 66 - 62 - 24 : parent.width - 132
                        y: 9
                        width: 62
                        horizontalAlignment: Text.AlignRight
                        text: pile.modelData.size
                        color: DoctorLook.text
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(13)
                        font.weight: Font.Bold
                    }
                    Text {
                        x: main.roomy ? parent.width - 170 - 66 - 12 : parent.width - 66
                        y: 9
                        width: 66
                        horizontalAlignment: Text.AlignRight
                        text: pile.modelData.canGoText
                        color: pile.modelData.canGo > 0 ? DoctorLook.tone(pile.modelData.tone).ink : DoctorLook.muted
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(13)
                        font.weight: Font.Bold
                    }
                    Text {
                        visible: main.roomy
                        x: parent.width - 170
                        y: 9
                        width: 170
                        text: pile.modelData.why
                        wrapMode: Text.Wrap
                        color: DoctorLook.muted
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(12)
                    }
                }
            }
            Text {
                visible: TempFiles.rows.length === 0
                width: parent.width
                text: qsTr("Your apps have left nothing behind in the temporary folders.")
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(12.5)
            }

            // How old they are: five bars, the ones that can go hatched
            Column {
                visible: page.total > 0
                width: parent.width
                topPadding: 14
                spacing: 6
                Text {
                    text: qsTr("How old they are")
                    color: DoctorLook.text
                    font.family: Theme.t.font
                    font.pixelSize: Theme.fs(12.5)
                    font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                }
                Row {
                    id: ages
                    width: parent.width
                    height: 92
                    spacing: 8
                    readonly property real most: Math.max(1, ...TempFiles.ages.map(a => Number(a.bytes)))
                    Repeater {
                        model: TempFiles.ages
                        delegate: Item {
                            id: age
                            required property var modelData
                            width: (ages.width - 32) / 5
                            height: ages.height
                            readonly property real barHeight: Math.max(modelData.bytes > 0 ? 3 : 1, 52 * Number(modelData.bytes) / ages.most)
                            Accessible.role: Accessible.StaticText
                            Accessible.name: modelData.label + ": " + modelData.size
                            Small {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: ageBar.top
                                anchors.bottomMargin: 4
                                text: age.modelData.bytes > 0 ? age.modelData.size : "0"
                            }
                            Loader {
                                id: ageBar
                                anchors.bottom: ageLabel.top
                                anchors.bottomMargin: 4
                                width: parent.width
                                height: age.barHeight
                                sourceComponent: age.modelData.old && age.modelData.bytes > 0 ? goBar : stayBar
                            }
                            Small {
                                id: ageLabel
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                text: age.modelData.label
                            }
                        }
                    }
                }
                Component {
                    id: goBar
                    GoBlock {}
                }
                Component {
                    id: stayBar
                    StayBlock {}
                }
            }

            Flow {
                visible: page.canGo > 0
                width: parent.width
                spacing: 10
                topPadding: 14
                PushButton {
                    primary: true
                    enabled: !TempFiles.working && !TempFiles.busy
                    text: qsTr("Remove %1 of old temporary files").arg(Doctor.size(page.canGo))
                    onClicked: page.openReview()
                }
                Text {
                    height: 30
                    verticalAlignment: Text.AlignVCenter
                    text: TempFiles.allHeld ? qsTr("Into the Doctor’s log first.")
                                            : qsTr("Those in memory go for good: a restart would clear them anyway.")
                    color: DoctorLook.muted
                    font.family: Theme.t.font
                    font.pixelSize: Theme.fs(12)
                }
            }
        }

        // ---- kept on purpose ----
        DocCard {
            id: kept
            width: page.wide ? 250 : parent.width
            padding: 14
            spacing: 0
            Row {
                spacing: 8
                bottomPadding: 8
                StatusIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    tone: "none"
                    size: 22
                }
                Column {
                    Text {
                        text: qsTr("Kept on purpose")
                        color: DoctorLook.text
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(13.5)
                        font.weight: Font.Bold
                        Accessible.role: Accessible.Heading
                    }
                    Small { text: qsTr("They rebuild slowly") }
                }
            }
            Repeater {
                model: TempFiles.kept
                delegate: Item {
                    id: cache
                    required property var modelData
                    width: parent.width
                    height: Math.max(28, cacheWords.height) + 16
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name + ", " + modelData.size + ". " + modelData.text
                    Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
                    AreaIcon {
                        y: 8
                        size: 28
                        area: cache.modelData.area
                        icon: DoctorLook.icons[cache.modelData.icon] || ""
                    }
                    Column {
                        id: cacheWords
                        x: 38
                        y: 8
                        width: parent.width - 38 - cacheSize.implicitWidth - 6
                        Text {
                            width: parent.width
                            text: cache.modelData.name
                            wrapMode: Text.Wrap
                            color: DoctorLook.text
                            font.family: Theme.t.font
                            font.pixelSize: Theme.fs(13)
                            font.weight: Font.DemiBold
                        }
                        Small {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: cache.modelData.text
                        }
                    }
                    Text {
                        id: cacheSize
                        anchors.right: parent.right
                        y: 14
                        text: cache.modelData.size
                        color: DoctorLook.text
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(13)
                        font.weight: Font.Bold
                    }
                }
            }
            Text {
                width: parent.width
                topPadding: 10
                text: qsTr("Clearing these frees space for a day, then makes everything slower while they come back.")
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(12)
                lineHeight: 1.1
            }
        }
    }
}
