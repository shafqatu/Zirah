import QtQuick
import Zirah.Ui
import Zirah.Doctor

// Exact copies (board DoctorClean, "Duplicates"): the same bytes in different
// places, grouped. One of each stays (the oldest, where it was filed; the
// person can pick another); the copies go to the Trash after the review sheet.
// It looks only when asked, gently, and can be stopped.
DocPage {
    id: page
    readonly property bool wide: innerWidth >= 820
    readonly property int groups: CopyFinder.groupCount
    readonly property int copies: CopyFinder.copyCount
    readonly property string spare: Doctor.size(CopyFinder.spareBytes)
    property bool showAll: false
    readonly property int shown: showAll ? Math.min(groups, 300) : Math.min(groups, 5)

    back: "space"
    backLabel: qsTr("Space", "room on the disk")
    title: CopyFinder.busy ? qsTr("Looking for exact copies…")
         : !CopyFinder.looked ? qsTr("Exact copies")
         : groups === 0 ? qsTr("No exact copies")
         : groups === 1 ? qsTr("Exact copies: %1 in 1 group").arg(spare)
         : qsTr("Exact copies: %1 in %n groups", "", groups).arg(spare)
    text: CopyFinder.busy ? qsTr("You can go on working: it reads slowly on purpose, so the computer stays quick.")
        : !CopyFinder.looked ? qsTr("Doctor reads your files to find the ones that are the same, byte for byte. It takes a while, and nothing changes while it looks.")
        : (CopyFinder.stopped ? qsTr("The look was stopped before the end, so there may be more.") + " " : "")
          + (groups === 0 ? qsTr("No two of your files of 1 MB or more are the same.")
                          : qsTr("The same bytes in different places. Doctor keeps one of each (the oldest, where you filed it); the copies go to the Trash."))
    move: CopyFinder.busy ? "reads" : !CopyFinder.looked ? "books" : groups === 0 ? "happy" : "idea"
    tools: [
        PushButton {
            visible: !CopyFinder.busy
            primary: !CopyFinder.looked
            icon: CopyFinder.looked ? DoctorLook.icons.refresh : DoctorLook.icons.search
            enabled: !CopyFinder.working
            text: CopyFinder.looked ? qsTr("Look again") : qsTr("Look for copies")
            onClicked: CopyFinder.lookAgain()
        },
        PushButton {
            visible: CopyFinder.busy
            text: qsTr("Stop")
            onClicked: CopyFinder.stop()
        }
    ]

    Component.onCompleted: takeAsk()
    Connections {
        target: CopyFinder
        function onChanged() { if (CopyFinder.reviewAsked) page.takeAsk() }
    }
    function takeAsk() {
        if (!CopyFinder.reviewAsked || CopyFinder.busy) return
        CopyFinder.reviewShown()
        if (!CopyFinder.looked) CopyFinder.lookAgain()
        else openReview()
    }
    function openReview() {
        const rows = CopyFinder.review()
        if (rows.length > 0)
            review.show(rows, qsTr("The copies that would go, each beside the one that stays. They’re your files, so they go to the Trash: you can put them back."))
    }
    // "Pictures › 2026 Summer"
    function placeOf(folder) {
        let w = Doctor.namesHidden ? Doctor.where(folder) : Doctor.where(folder)   // read here, so the text follows the switch
        if (w === "~") return qsTr("Home folder")
        if (w.startsWith("~/")) w = w.slice(2)
        return w.split("/").join(" › ")
    }

    property ReviewSheet sheet: ReviewSheet {
        id: review
        parent: page
        onChosen: (keys) => CopyFinder.trash(keys)
    }

    // ---- small pieces ----
    // A group's picture: the photo itself (small), or its kind's icon; never the photo while a friend looks
    component Thumb: Rectangle {
        id: thumb
        property string kind: "other"
        property string path: ""
        readonly property string area: ({ image: "space", video: "net", archive: "disk", doc: "space" })[kind] || "doc"
        readonly property bool picture: kind === "image" && !Doctor.namesHidden && photo.status === Image.Ready
        width: 58
        height: 44
        radius: DoctorLook.itemR
        color: DoctorLook.hue(area).soft
        border.width: 1
        border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
        clip: true
        Image {
            id: photo
            anchors.fill: parent
            anchors.margins: 1
            visible: thumb.picture
            source: thumb.kind === "image" && !Doctor.namesHidden && thumb.path !== "" ? "file://" + thumb.path : ""
            sourceSize: Qt.size(116, 88)
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: false
        }
        PathIcon {
            visible: !thumb.picture
            anchors.centerIn: parent
            size: 22
            lineWidth: 2
            color: DoctorLook.hue(thumb.area).ink
            path: DoctorLook.icons[({ image: "image", video: "film", archive: "zip" })[thumb.kind] || "doc"]
        }
    }
    component Pill: Rectangle {
        id: pill
        property string tone: "ok"
        property string text: ""
        readonly property var tn: DoctorLook.tone(tone)
        width: pillText.implicitWidth + 16
        height: 20
        radius: DoctorLook.pillR
        color: tn.soft
        border.width: DoctorLook.mono || DoctorLook.classic ? 1 : 0
        border.color: DoctorLook.mono ? DoctorLook.ink : tn.line
        Text {
            id: pillText
            anchors.centerIn: parent
            text: pill.text
            color: pill.tn.ink
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(11.5)
            font.weight: Font.DemiBold
        }
    }
    // One step of the funnel: how many were still in after it
    component Step: Column {
        id: step
        property string label: ""
        property real count: 0
        property real of: 1
        width: parent ? parent.width : 0
        spacing: 3
        Item {
            width: parent.width
            height: stepLabel.height
            Text {
                id: stepLabel
                width: parent.width - stepCount.implicitWidth - 6
                text: step.label
                elide: Text.ElideRight
                color: DoctorLook.muted
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(11.5)
            }
            Text {
                id: stepCount
                anchors.right: parent.right
                text: Number(step.count).toLocaleString(Qt.locale(), "f", 0)
                color: DoctorLook.text
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(11.5)
                font.weight: Font.Bold
            }
        }
        BarTrack {
            thickness: 6
            value: step.of > 0 ? Math.max(step.count > 0 ? 0.03 : 0, step.count / step.of) : 0
            fill: DoctorLook.hues.space.fill
        }
    }

    // ---- while it looks ----
    DocCard {
        visible: CopyFinder.busy
        spacing: 10
        Accessible.role: Accessible.ProgressBar
        Accessible.name: CopyFinder.progress
        Row {
            spacing: 10
            StatusIcon {
                anchors.verticalCenter: parent.verticalCenter
                tone: "now"
                size: 22
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: CopyFinder.progress
                color: DoctorLook.text
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(13.5)
                font.weight: Font.DemiBold
            }
        }
        BarTrack {
            visible: CopyFinder.fraction >= 0
            value: CopyFinder.fraction
            fill: DoctorLook.hues.space.fill
        }
        Text {
            width: parent.width
            text: qsTr("Files of 1 MB or more in your home folder. Hidden folders, Lockers’ boxes and virtual machines are left out.")
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(12)
        }
    }

    // ---- the groups, and how they were found ----
    Flow {
        width: parent.width
        spacing: 12
        visible: !CopyFinder.busy

        DocCard {
            id: list
            visible: CopyFinder.looked && page.groups > 0
            width: page.wide ? parent.width - side.width - 12 : parent.width
            padding: 16
            spacing: 0
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Groups of copies")
            Repeater {
                model: CopyFinder.groups.slice(0, page.shown)
                delegate: Item {
                    id: group
                    required property var modelData
                    width: list.width - 32
                    height: groupBody.height + 20
                    Rectangle {
                        visible: group.modelData.index > 0
                        width: parent.width
                        height: 1
                        color: DoctorLook.line
                    }
                    Thumb {
                        y: 10
                        kind: group.modelData.kind
                        path: group.modelData.path
                    }
                    Column {
                        id: groupBody
                        x: 70
                        y: 10
                        width: parent.width - 70
                        spacing: 5
                        Row {
                            width: parent.width
                            spacing: 8
                            Text {
                                id: groupName
                                width: Math.min(implicitWidth, parent.width - groupCount.implicitWidth - 8)
                                text: Doctor.namesHidden ? Doctor.nameOf(group.modelData.path) : Doctor.nameOf(group.modelData.path)
                                elide: Text.ElideMiddle
                                color: DoctorLook.text
                                font.family: Theme.t.font
                                font.pixelSize: Theme.fs(13.5)
                                font.weight: Font.Bold
                            }
                            Text {
                                id: groupCount
                                anchors.baseline: groupName.baseline
                                text: qsTr("%n copies · %1 each", "", group.modelData.count).arg(group.modelData.each)
                                color: DoctorLook.muted
                                font.family: Theme.t.font
                                font.pixelSize: Theme.fs(12)
                            }
                        }
                        Repeater {
                            model: group.modelData.files
                            delegate: Item {
                                id: place
                                required property var modelData
                                required property int index
                                readonly property bool kept: index === group.modelData.keep
                                width: groupBody.width
                                height: 22
                                DocRadio {
                                    anchors.verticalCenter: parent.verticalCenter
                                    checked: place.kept
                                    name: qsTr("Keep the one in %1").arg(page.placeOf(place.modelData.folder))
                                    onPicked: CopyFinder.keep(group.modelData.index, place.index)
                                }
                                Text {
                                    x: 26
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 26 - placeEnd.width - 8
                                    text: page.placeOf(place.modelData.folder)
                                    elide: Text.ElideMiddle
                                    color: place.kept ? DoctorLook.text : DoctorLook.muted
                                    font.family: Theme.t.font
                                    font.pixelSize: Theme.fs(12.5)
                                }
                                Item {
                                    id: placeEnd
                                    anchors.right: parent.right
                                    width: Math.max(keptPill.width, goWords.implicitWidth)
                                    height: parent.height
                                    Pill {
                                        id: keptPill
                                        visible: place.kept
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        tone: "ok"
                                        text: qsTr("Kept")
                                    }
                                    Text {
                                        id: goWords
                                        visible: !place.kept
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: qsTr("to the Trash")
                                        color: DoctorLook.muted
                                        font.family: Theme.t.font
                                        font.pixelSize: Theme.fs(11.5)
                                    }
                                }
                            }
                        }
                    }
                }
            }
            // The rest, when there are more
            Item {
                visible: page.groups > page.shown || page.showAll && page.groups > 5
                width: parent.width
                height: visible ? 36 : 0
                Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
                Row {
                    y: 10
                    spacing: 8
                    Text {
                        visible: page.groups > page.shown
                        text: page.groups - page.shown === 1 ? qsTr("and 1 more group") : qsTr("and %n more groups", "", page.groups - page.shown)
                        color: DoctorLook.muted
                        font.family: Theme.t.font
                        font.pixelSize: Theme.fs(12.5)
                    }
                    ReviewSheet.TextLink {
                        visible: page.groups > 5
                        text: page.showAll ? qsTr("Show fewer") : qsTr("Show all")
                        onActivated: page.showAll = !page.showAll
                    }
                }
            }
            Flow {
                width: parent.width
                spacing: 10
                topPadding: 12
                PushButton {
                    primary: true
                    icon: DoctorLook.icons.trash
                    enabled: !CopyFinder.working && page.copies > 0
                    text: page.copies === 1 ? qsTr("Move 1 copy to the Trash") : qsTr("Move %n copies to the Trash", "", page.copies)
                    onClicked: page.openReview()
                }
                Text {
                    height: 30
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Your files, so they go to the Trash: you can put them back.")
                    color: DoctorLook.muted
                    font.family: Theme.t.font
                    font.pixelSize: Theme.fs(12)
                }
            }
        }

        // Nothing found, or not looked yet: a picture of what it does
        DocCard {
            visible: !(CopyFinder.looked && page.groups > 0)
            width: page.wide ? parent.width - side.width - 12 : parent.width
            area: "space"
            spacing: 12
            Row {
                spacing: 14
                Repeater {
                    model: ["image", "doc", "video"]
                    delegate: Thumb {
                        required property var modelData
                        kind: modelData
                    }
                }
            }
            Text {
                width: parent.width
                text: CopyFinder.looked ? qsTr("Nothing to do here. Doctor looks again only when you ask.")
                                        : qsTr("Same size first, then the same first and last bytes, then the same fingerprint, then every byte. Only files that match all the way are called copies.")
                wrapMode: Text.Wrap
                color: DoctorLook.text
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(13)
            }
        }

        Column {
            id: side
            width: page.wide ? 248 : parent.width
            spacing: 12
            DocCard {
                padding: 14
                spacing: 8
                Text {
                    text: qsTr("How copies are found")
                    color: DoctorLook.text
                    font.family: Theme.t.font
                    font.pixelSize: Theme.fs(13)
                    font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width
                    text: qsTr("Same size first, then the same fingerprint (a checksum). Two files are only called copies when every byte matches.")
                    wrapMode: Text.Wrap
                    color: DoctorLook.muted
                    font.family: Theme.t.font
                    font.pixelSize: Theme.fs(12.5)
                    lineHeight: 1.1
                }
                // The real counts of the last look
                Column {
                    visible: CopyFinder.looked && CopyFinder.counts.looked > 0
                    width: parent.width
                    spacing: 6
                    Step { label: qsTr("Files looked at"); count: CopyFinder.counts.looked; of: CopyFinder.counts.looked }
                    Step { label: qsTr("The same size as another"); count: CopyFinder.counts.sameSize; of: CopyFinder.counts.looked }
                    Step { label: qsTr("Same first and last bytes"); count: CopyFinder.counts.sameEdges; of: CopyFinder.counts.looked }
                    Step { label: qsTr("Same fingerprint"); count: CopyFinder.counts.sameHash; of: CopyFinder.counts.looked }
                    Step { label: qsTr("Every byte the same"); count: CopyFinder.counts.exact; of: CopyFinder.counts.looked }
                }
            }
            DocCard {
                padding: 14
                spacing: 6
                Text {
                    text: qsTr("Look-alike photos")
                    color: DoctorLook.text
                    font.family: Theme.t.font
                    font.pixelSize: Theme.fs(13)
                    font.weight: Font.Bold
                }
                Text {
                    width: parent.width
                    text: qsTr("Photos that only look almost the same aren’t compared yet: only exact copies are.")
                    wrapMode: Text.Wrap
                    color: DoctorLook.muted
                    font.family: Theme.t.font
                    font.pixelSize: Theme.fs(12.5)
                }
            }
        }
    }
}
