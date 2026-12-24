import QtQuick
import Zirah.Ui
import Zirah.Doctor

// Space (board DoctorClean, "Space"): how full the disk is and what fills it,
// with what could go hatched; then three piles: what can go safely (nothing
// the person made), what to look at first (Doctor asks about each), and what
// Doctor never touches. Nothing goes until the review sheet has shown the list.
DocPage {
    id: page
    readonly property bool wide: innerWidth >= 860
    readonly property bool looked: SpaceCheck.looked
    readonly property real safeBytes: SpaceCheck.safeBytes
    readonly property real lookBytes: SpaceCheck.lookBytes
    readonly property real canGo: safeBytes + lookBytes
    readonly property int safeCount: SpaceCheck.safe.length
    readonly property var disk: SpaceCheck.disk

    title: !looked ? qsTr("Space", "room on the disk")
         : canGo >= 100e6 ? qsTr("Up to %1 can go").arg(Doctor.size(canGo))
         : qsTr("Disk %1% full: %2 free").arg(disk.percent).arg(disk.freeText)
    text: !looked ? qsTr("Looking at what fills the disk. Nothing changes while Doctor looks.")
        : SpaceCheck.busy ? qsTr("Looking again… %1").arg(SpaceCheck.progress)
        : safeBytes > 0 && lookBytes > 0 ? qsTr("%1 safely, and %2 more if you agree. Nothing goes until you’ve seen the list.").arg(Doctor.size(safeBytes)).arg(Doctor.size(lookBytes))
        : safeBytes > 0 ? qsTr("%1 safely. Nothing goes until you’ve seen the list.").arg(Doctor.size(safeBytes))
        : lookBytes > 0 ? qsTr("%1 if you agree: Doctor asks about each.").arg(Doctor.size(lookBytes))
        : qsTr("Nothing needs to go. Your own files are never touched without asking.")
    move: !looked || SpaceCheck.busy ? "reads" : canGo >= 100e6 ? "idea" : "happy"
    // Beside the title when there's room, else at the top of the page
    readonly property bool roomyHead: innerWidth >= 700
    tools: [
        ReviewButton { visible: page.roomyHead && page.looked && page.safeCount > 0 },
        LookButton { visible: page.roomyHead && page.looked }
    ]
    component ReviewButton: PushButton {
        primary: true
        icon: DoctorLook.icons.eye
        enabled: !SpaceCheck.working
        text: page.safeCount === 1 ? qsTr("Review 1 thing…") : qsTr("Review %n things…", "", page.safeCount)
        onClicked: page.openReview("safe")
    }
    component LookButton: PushButton {
        icon: DoctorLook.icons.refresh
        enabled: !SpaceCheck.busy && !SpaceCheck.working
        text: qsTr("Look again")
        onClicked: { SpaceCheck.lookAgain(); TempFiles.lookAgain() }
    }

    Component.onCompleted: {
        if (!SpaceCheck.looked && !SpaceCheck.busy) SpaceCheck.lookAgain()
        if (!TempFiles.looked && !TempFiles.busy) TempFiles.lookAgain()
        takeAsk()
    }
    // "Review what can go…" from a check-up's finding, or a row's own button
    Connections {
        target: SpaceCheck
        function onReviewAskedChanged() { page.takeAsk() }
        function onChanged() { if (SpaceCheck.reviewAsked !== "") page.takeAsk() }
    }
    function takeAsk() {
        const set = SpaceCheck.reviewAsked
        if (set === "" || !SpaceCheck.looked) return
        SpaceCheck.reviewShown()
        openReview(set)
    }
    function openReview(set) {
        const rows = SpaceCheck.review(set)
        if (rows.length === 0) return
        const words = set === "downloads" ? qsTr("Files in Downloads you haven’t opened for 90 days. Tick the ones that can go: they go to the Trash, so you can put them back.")
                    : set === "builds" ? qsTr("Folders a project makes again when it’s built. Tick the ones that can go: they go to the Trash.")
                    : set.startsWith("model:") ? qsTr("An AI model that isn’t the one in use. Control Panel › Professor can download it again whenever you like.")
                    : ""
        review.show(rows, words)
    }

    property ReviewSheet sheet: ReviewSheet {
        id: review
        parent: page
        onChosen: (keys) => SpaceCheck.remove(keys)
    }

    // ---- small pieces ----
    // A part of the disk's bar: its colour, or hatched; in Mono every other one is paper with a line
    component Swatch: Rectangle {
        property string kind: ""
        property int place: 0
        readonly property bool hatched: kind === "cango"
        color: hatched || kind === "free" ? (kind === "free" ? DoctorLook.track : "transparent")
             : DoctorLook.mono ? (place % 2 === 0 ? DoctorLook.ink : DoctorLook.paper)
             : DoctorLook.hues[page.hueOf(kind)].fill
        border.width: DoctorLook.mono && !hatched && place % 2 === 1 || kind === "free" ? 1 : 0
        border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
        ReviewSheet.Hatch { visible: parent.hatched; anchors.fill: parent }
    }
    function hueOf(kind) { return ({ system: "updates", apps: "disk", files: "space", lockers: "safety", other: "doc" })[kind] || "doc" }

    // A pile's row: what it is, how big, where it would go, and its own button
    component Thing: Item {
        id: thing
        required property var modelData
        readonly property string action: modelData.action || ""
        width: parent ? parent.width : 0
        height: thingWords.height + 18
        Accessible.role: Accessible.ListItem
        Accessible.name: modelData.name + (modelData.size ? ", " + modelData.size : "") + ". " + (modelData.detail || "")
        Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
        AreaIcon {
            x: 0
            y: 9
            size: 28
            area: thing.modelData.area
            icon: DoctorLook.icons[thing.modelData.icon] || ""
        }
        Column {
            id: thingWords
            x: 38
            y: 9
            width: parent.width - 38
            spacing: 2
            Item {
                width: parent.width
                height: Math.max(thingName.height, thingSize.height)
                Text {
                    id: thingName
                    width: parent.width - thingSize.implicitWidth - 8
                    text: thing.modelData.name
                    wrapMode: Text.Wrap
                    color: DoctorLook.text
                    font.family: Theme.t.font
                    font.pixelSize: Theme.fs(13)
                    font.weight: Font.DemiBold
                }
                Text {
                    id: thingSize
                    anchors.right: parent.right
                    text: thing.modelData.size || ""
                    color: DoctorLook.text
                    font.family: Theme.t.font
                    font.pixelSize: Theme.fs(13)
                    font.weight: Font.Bold
                }
            }
            Text {
                visible: text !== ""
                width: parent.width
                text: thing.modelData.detail || ""
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(11.5)
                lineHeight: 1.1
            }
            Flow {
                width: parent.width
                spacing: 8
                topPadding: 3
                ReviewSheet.WhereTag {
                    where: thing.modelData.where
                }
                PushButton {
                    visible: thing.action !== ""
                    height: 24
                    fontSize: 12
                    padding: 10
                    enabled: !SpaceCheck.working
                    text: thing.modelData.actionLabel || ""
                    onClicked: Doctor.run(thing.action)
                }
            }
        }
    }

    // One of the three piles
    component Pile: DocCard {
        id: pile
        property string mark: "ok"
        property string heading: ""
        property string sub: ""
        property string total: ""
        padding: 14
        spacing: 0
        Accessible.role: Accessible.Grouping
        Accessible.name: heading
        Item {
            width: parent.width
            height: Math.max(26, pileWords.height) + 8
            StatusIcon {
                tone: pile.mark
                size: 24
            }
            Column {
                id: pileWords
                x: 32
                width: parent.width - 32 - pileTotal.implicitWidth - 8
                Text {
                    width: parent.width
                    text: pile.heading
                    elide: Text.ElideRight
                    color: DoctorLook.text
                    font.family: Theme.t.font
                    font.pixelSize: Theme.fs(14)
                    font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width
                    text: pile.sub
                    elide: Text.ElideRight
                    color: DoctorLook.muted
                    font.family: Theme.t.font
                    font.pixelSize: Theme.fs(11.5)
                }
            }
            Text {
                id: pileTotal
                anchors.right: parent.right
                y: 2
                text: pile.total
                color: DoctorLook.text
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(15)
                font.weight: Font.Bold
            }
        }
    }
    component Quiet: Text {
        width: parent ? parent.width : 0
        topPadding: 8
        wrapMode: Text.Wrap
        color: DoctorLook.muted
        font.family: Theme.t.font
        font.pixelSize: Theme.fs(12)
    }

    Flow {
        visible: !page.roomyHead && page.looked
        width: parent.width
        spacing: 8
        ReviewButton { visible: page.safeCount > 0 }
        LookButton {}
    }

    // ---- while it looks the first time: what it's doing, in words ----
    DocCard {
        visible: !page.looked
        spacing: 10
        Accessible.role: Accessible.ProgressBar
        Accessible.name: SpaceCheck.progress
        Row {
            spacing: 10
            StatusIcon {
                anchors.verticalCenter: parent.verticalCenter
                tone: "now"
                size: 22
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: SpaceCheck.progress !== "" ? SpaceCheck.progress : qsTr("Looking at the disk…")
                color: DoctorLook.text
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(13.5)
                font.weight: Font.DemiBold
            }
        }
        BarTrack {
            visible: SpaceCheck.fraction >= 0
            value: SpaceCheck.fraction
        }
        Text {
            width: parent.width
            text: qsTr("It reads sizes only: what’s in your files isn’t opened.")
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(12)
        }
    }

    // ---- the disk ----
    DocCard {
        visible: page.looked
        padding: 14
        spacing: 8
        Item {
            width: parent.width
            height: diskTitle.height
            Text {
                id: diskTitle
                width: parent.width - hatchNote.implicitWidth - 12
                text: [page.disk.name, page.disk.totalText, qsTr("%1% full").arg(page.disk.percent)].filter(s => s).join(" · ")
                elide: Text.ElideRight
                color: DoctorLook.text
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(13)
                font.weight: Font.Bold
            }
            Text {
                id: hatchNote
                anchors.right: parent.right
                anchors.baseline: diskTitle.baseline
                text: qsTr("hatched: what can go")
                color: DoctorLook.muted
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(12)
            }
        }
        Rectangle {
            id: diskBar
            width: parent.width
            height: 22
            radius: DoctorLook.square ? 0 : 5
            color: DoctorLook.track
            border.width: 1
            border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
            clip: true
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("%1 used of %2; %3 free").arg(page.disk.usedText).arg(page.disk.totalText).arg(page.disk.freeText)
            Row {
                x: 1
                y: 1
                height: parent.height - 2
                Repeater {
                    model: SpaceCheck.segments
                    delegate: Item {
                        required property var modelData
                        required property int index
                        width: Math.max(0, modelData.share * (diskBar.width - 2))
                        height: parent.height
                        Swatch {
                            anchors.fill: parent
                            anchors.rightMargin: 1.5
                            kind: parent.modelData.kind
                            place: parent.index
                        }
                    }
                }
            }
        }
        Flow {
            width: parent.width
            spacing: 14
            Repeater {
                model: SpaceCheck.segments.concat([{ kind: "free", name: qsTr("Free"), bytes: page.disk.free }])
                delegate: Row {
                    required property var modelData
                    required property int index
                    spacing: 5
                    Swatch {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10
                        height: 10
                        radius: DoctorLook.square ? 0 : 2
                        kind: parent.modelData.kind
                        place: parent.index
                        border.width: 1
                        border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
                    }
                    Text {
                        text: parent.modelData.name
                        color: DoctorLook.muted
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(12)
                    }
                    Text {
                        text: Doctor.size(parent.modelData.bytes)
                        color: DoctorLook.text
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(12)
                        font.weight: Font.Bold
                    }
                }
            }
        }
    }

    // ---- the three piles: side by side when there's room ----
    Grid {
        id: piles
        visible: page.looked
        width: parent.width
        columns: page.wide ? 3 : 1
        spacing: 10
        readonly property real unit: (width - 20) / 3.2
        Pile {
            width: page.wide ? piles.unit * 1.15 : piles.width
            mark: "ok"
            heading: qsTr("Can go safely")
            sub: qsTr("Nothing you made")
            total: page.safeBytes > 0 ? Doctor.size(page.safeBytes) : ""
            Repeater {
                model: SpaceCheck.safe
                delegate: Thing {}
            }
            Quiet {
                visible: SpaceCheck.safe.length === 0
                text: qsTr("Nothing here right now: no unused images, leftovers or old temporary files.")
            }
        }
        Pile {
            width: page.wide ? piles.unit * 1.15 : piles.width
            mark: "warn"
            heading: qsTr("Look first")
            sub: qsTr("Doctor asks about each")
            total: page.lookBytes > 0 ? Doctor.size(page.lookBytes) : ""
            Repeater {
                model: SpaceCheck.look
                delegate: Thing {}
            }
        }
        Pile {
            width: page.wide ? piles.unit * 0.9 : piles.width
            mark: "none"
            heading: qsTr("Never touched")
            sub: qsTr("Doctor keeps out")
            Repeater {
                model: SpaceCheck.never
                delegate: Item {
                    id: kept
                    required property var modelData
                    width: parent.width
                    height: keptWords.height + 14
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name + ". " + modelData.text
                    Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
                    PathIcon {
                        x: 0
                        y: 9
                        size: 14
                        lineWidth: 2
                        color: DoctorLook.muted
                        path: DoctorLook.icons.lock
                    }
                    Column {
                        id: keptWords
                        x: 22
                        y: 7
                        width: parent.width - 22
                        spacing: 1
                        Item {
                            width: parent.width
                            height: keptName.height
                            Text {
                                id: keptName
                                width: parent.width - keptSize.implicitWidth - 6
                                text: kept.modelData.name
                                wrapMode: Text.Wrap
                                color: DoctorLook.text
                                font.family: Theme.t.font
                                font.pixelSize: Theme.fs(12.5)
                                font.weight: Font.Bold
                            }
                            Text {
                                id: keptSize
                                anchors.right: parent.right
                                text: kept.modelData.size || ""
                                color: DoctorLook.muted
                                font.family: Theme.t.font
                                font.pixelSize: Theme.fs(12)
                            }
                        }
                        Text {
                            width: parent.width
                            text: kept.modelData.text
                            wrapMode: Text.Wrap
                            color: DoctorLook.muted
                            font.family: Theme.t.font
                            font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }
        }
    }
}
