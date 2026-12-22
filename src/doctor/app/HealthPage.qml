import QtQuick
import Zirah.Ui
import Zirah.Doctor

// Disk and battery (board DoctorAround › Disk and battery): from the disks'
// own reports (SMART, read by Disk health every 10 minutes) and the battery's
// own numbers. An early warning names the disk, shows how it's going, and asks
// for a copy first; never scary words. Doctor shows; Disk health and Backup do.
DocPage {
    id: page
    title: qsTr("Disk and battery")
    text: qsTr("From the disks’ own reports and the battery’s own numbers. An early warning comes with time to act.")
    move: "calm"
    say: page.worst === "bad" || page.worst === "warn" ? qsTr("A copy first, then a new drive.") : ""

    Component.onCompleted: HealthCheck.refreshGlance()

    readonly property real contentWidth: Math.min(page.innerWidth, 1300)
    readonly property bool side: contentWidth >= 820
    readonly property real half: side ? (contentWidth - 14) / 2 : contentWidth
    readonly property string worst: HealthCheck.disks.length > 0 ? HealthCheck.disks[0].tone : "none"
    readonly property var battery: HealthCheck.battery

    function number(n) { return Number(n).toLocaleString(Qt.locale(), "f", 0) }

    // ---- small pieces ----
    component Pill: Rectangle {
        id: pill
        property string tone: "info"
        property string text: ""
        readonly property var tn: DoctorLook.tone(tone)
        width: pillText.implicitWidth + 18; height: 20
        radius: DoctorLook.pillR
        color: DoctorLook.mono ? DoctorLook.paper : tn.soft
        border.width: DoctorLook.mono ? 1 : 0
        border.color: DoctorLook.ink
        Text { id: pillText; anchors.centerIn: parent; text: pill.text; color: DoctorLook.mono ? DoctorLook.ink : pill.tn.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
    }
    // A card's head: the icon, two lines, a pill on the right
    component Head: Item {
        id: hd
        property string area: "disk"
        property string icon: ""
        property string title: ""
        property string sub: ""
        property string tone: "none"
        property string pill: ""
        width: parent ? parent.width : 0
        height: Math.max(hdWords.height, 40)
        AreaIcon { area: hd.area; icon: hd.icon; size: 40 }
        Column {
            id: hdWords
            x: 52
            width: parent.width - x - (hdPill.visible ? hdPill.width + 10 : 0)
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { width: parent.width; text: hd.title; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
            Text { width: parent.width; text: hd.sub; wrapMode: Text.Wrap; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
        Pill { id: hdPill; visible: hd.pill !== ""; anchors.right: parent.right; y: 2; tone: hd.tone; text: hd.pill }
    }
    // A number and what it is
    component Stat: Rectangle {
        id: st
        property string name: ""
        property string value: ""
        height: 52
        radius: DoctorLook.itemR
        color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.mix(DoctorLook.card, DoctorLook.text, DoctorLook.dk ? 0.06 : 0.03)
        border.width: 1
        border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
        Accessible.role: Accessible.StaticText
        Accessible.name: name + ": " + value
        Column {
            x: 10; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 20
            spacing: 1
            Text { width: parent.width; text: st.value; elide: Text.ElideRight; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold }
            Text { width: parent.width; text: st.name; elide: Text.ElideRight; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
        }
    }
    // A few weeks as bars, oldest first, the number over each that isn't nothing
    component WeekBars: Item {
        id: wb
        property var values: []
        property color fill: DoctorLook.tone("warn").fill
        readonly property real most: Math.max(1, ...values.map((v) => Number(v) || 0))
        width: parent ? parent.width : 0
        height: 86
        Accessible.role: Accessible.Chart
        Accessible.name: qsTr("Each week, oldest first: %1").arg(values.join(", "))
        Row {
            id: bars
            width: parent.width
            height: 64
            spacing: 6
            Repeater {
                model: wb.values
                delegate: Item {
                    required property var modelData
                    width: (bars.width - (wb.values.length - 1) * bars.spacing) / Math.max(1, wb.values.length)
                    height: bars.height
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: Math.max(2, (Number(modelData) || 0) / wb.most * (parent.height - 16))
                        radius: DoctorLook.square ? 0 : 3
                        color: DoctorLook.mono ? DoctorLook.ink : (Number(modelData) || 0) > 0 ? wb.fill : DoctorLook.track
                    }
                    Text {
                        visible: (Number(modelData) || 0) > 0
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: parent.height - Math.max(2, (Number(modelData) || 0) / wb.most * (parent.height - 16)) - 15
                        text: page.number(modelData)
                        color: DoctorLook.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                    }
                }
            }
        }
        Text { y: 68; text: qsTr("8 weeks ago"); color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
        Text { y: 68; anchors.right: parent.right; text: qsTr("this week"); color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
    }

    // One disk, as its own report says
    component DiskCard: DocCard {
        id: dc
        property var d: ({})
        readonly property bool trouble: d.tone === "warn" || d.tone === "bad"
        readonly property bool hot: (d.reasons || []).indexOf("hot") >= 0
        tone: trouble ? d.tone : ""
        spacing: 12
        Head {
            area: "disk"
            icon: (dc.d.kind || "") === "usb" ? DoctorLook.icons.plug : DoctorLook.icons.disk
            title: dc.d.label || dc.d.name || ""
            sub: (dc.d.label !== dc.d.name ? dc.d.name + " · " : "") + (dc.d.where || "")
            tone: dc.d.tone || "none"
            pill: dc.d.pill || ""
        }
        // Early warning or worse: what it found, how it's going, a copy first
        Column {
            visible: dc.trouble
            width: parent.width
            spacing: 10
            Text { width: parent.width; text: dc.d.title || ""; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
            Text {
                width: parent.width
                text: (dc.d.text || "") + (dc.hot ? "" : " " + (HealthCheck.backupSetUp ? qsTr("Keep your backup current, and plan a new drive.") : qsTr("Keep a second copy of what’s on it, and plan a new drive.")))
                wrapMode: Text.Wrap
                color: DoctorLook.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
            }
            Text {
                visible: !dc.hot && (dc.d.growth || []).some((v) => v > 0)
                width: parent.width
                text: dc.d.growthOf === "bad" ? qsTr("Parts of the disk moved aside, each week") : qsTr("Data it couldn’t read back, each week")
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            WeekBars { visible: !dc.hot && (dc.d.growth || []).some((v) => v > 0); values: dc.d.growth || []; fill: DoctorLook.tone(dc.d.tone).fill }
            Flow {
                width: parent.width
                spacing: 8
                PushButton {
                    visible: !dc.hot
                    text: HealthCheck.backupSetUp ? qsTr("Back up now") : qsTr("Set up Backup…")
                    icon: DoctorLook.icons.backup
                    primary: true
                    fontSize: 12.5
                    onClicked: Doctor.run(HealthCheck.backupSetUp ? "do:health:backup" : "cp:backup")
                }
                PushButton { visible: !dc.hot; text: qsTr("Why it matters"); fontSize: 12.5; onClicked: why.open() }
                PushButton { text: qsTr("Details"); fontSize: 12.5; onClicked: Doctor.openSettings("hardware/storage/" + dc.d.key) }
            }
        }
        // Healthy or not reported: how worn, its numbers, its warmth
        Column {
            visible: !dc.trouble
            width: parent.width
            spacing: 10
            Text { visible: dc.d.tone === "none"; width: parent.width; text: dc.d.text || ""; wrapMode: Text.Wrap; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
            Column {
                visible: (dc.d.lifeLeft === undefined ? -1 : dc.d.lifeLeft) >= 0
                width: parent.width
                spacing: 6
                Text {
                    width: parent.width
                    text: qsTr("Worn: %1% of the life it’s rated for").arg(100 - (dc.d.lifeLeft || 0))
                    wrapMode: Text.Wrap
                    color: DoctorLook.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                BarTrack { value: (100 - (dc.d.lifeLeft || 0)) / 100; fill: DoctorLook.hues.disk.fill; thickness: 10 }
            }
            Grid {
                id: stats
                visible: (dc.d.stats || []).length > 0
                width: parent.width
                columns: Math.max(1, (dc.d.stats || []).length)
                columnSpacing: 8
                Repeater {
                    model: dc.d.stats || []
                    delegate: Stat {
                        required property var modelData
                        width: (stats.width - (stats.columns - 1) * stats.columnSpacing) / stats.columns
                        name: modelData.name
                        value: modelData.value
                    }
                }
            }
            Item {
                visible: (dc.d.warmth || []).length > 1
                width: parent.width
                height: warmWords.height + 64
                Column {
                    id: warmWords
                    width: parent.width
                    spacing: 1
                    Text { text: qsTr("Warmth today"); color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text {
                        text: dc.d.temp ? qsTr("%1 °C now, %2 °C at most").arg(dc.d.temp).arg(Math.round(dc.d.hottest || dc.d.temp)) : qsTr("%1 °C at most").arg(Math.round(dc.d.hottest || 0))
                        color: DoctorLook.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                SparkLine {
                    y: warmWords.height + 6
                    width: parent.width; height: 56
                    values: dc.d.warmth || []
                    low: 25; high: Math.max(75, (dc.d.hottest || 0) + 5)
                    color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.hues.heat.fill
                    wash: DoctorLook.mono ? "transparent" : DoctorLook.hues.heat.wash
                    Accessible.role: Accessible.Chart
                    Accessible.name: qsTr("Warmth over the last day")
                }
            }
            Row {
                spacing: 8
                PushButton { text: qsTr("Details"); fontSize: 12; onClicked: Doctor.openSettings("hardware/storage/" + dc.d.key) }
            }
        }
    }

    // ---- nothing reported yet ----
    DocCard {
        visible: HealthCheck.read && HealthCheck.disks.length === 0
        width: page.contentWidth
        Row {
            width: parent.width
            spacing: 12
            StatusIcon { tone: "none"; size: 26 }
            Column {
                width: parent.width - 38
                spacing: 3
                Text { width: parent.width; text: HealthCheck.reportRead ? qsTr("No disk here reports its health") : qsTr("Disk health hasn’t reported yet"); wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                Text {
                    width: parent.width
                    text: HealthCheck.reportRead ? qsTr("Some disks, and most virtual ones, give no readings Zirah can read.")
                                                 : qsTr("It reads the disks every 10 minutes, and its report isn’t on this computer yet.")
                    wrapMode: Text.Wrap
                    color: DoctorLook.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
    }
    Text {
        visible: !HealthCheck.read
        width: page.contentWidth
        text: qsTr("Reading the disks’ reports…")
        color: DoctorLook.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
    }

    // ---- the disks, the worst first, and the battery ----
    Flow {
        width: page.contentWidth
        spacing: 14
        Repeater {
            model: HealthCheck.disks
            delegate: DiskCard {
                required property var modelData
                width: page.half
                d: modelData
            }
        }

        DocCard {
            id: batCard
            visible: page.battery.here === true && (page.battery.health === undefined ? -1 : page.battery.health) >= 0
            width: page.half
            spacing: 12
            readonly property int health: page.battery.health || 0
            readonly property var months: page.battery.months || []
            Head {
                area: "battery"
                icon: DoctorLook.icons.battery
                title: qsTr("The battery holds %1% of what it did new").arg(batCard.health)
                sub: {
                    const parts = []
                    if ((page.battery.capacityText || "") !== "") parts.push(page.battery.capacityText)
                    const n = page.battery.cycles === undefined ? -1 : page.battery.cycles
                    if (n === 1) parts.push(qsTr("1 charge"))
                    else if (n > 1) parts.push(qsTr("%1 charges").arg(page.number(n)))
                    parts.push(qsTr("read from the battery itself"))
                    return parts.join(" · ")
                }
                tone: batCard.health >= 80 ? "ok" : batCard.health >= 50 ? "info" : "warn"
                pill: batCard.health >= 80 ? qsTr("Good") : batCard.health >= 50 ? qsTr("Worn") : qsTr("Much worn")
            }
            // Its past, as Doctor noted it (one sample a day while it looks)
            Item {
                visible: batCard.months.length >= 2
                width: parent.width
                height: 112
                readonly property real low: Math.min(70, ...batCard.months.map((m) => m.health)) - 2
                SparkLine {
                    id: batLine
                    width: parent.width; height: 92
                    values: batCard.months.map((m) => m.health)
                    low: parent.low; high: 100
                    color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.hues.disk.fill
                    wash: DoctorLook.mono ? "transparent" : DoctorLook.hues.disk.wash
                    Accessible.role: Accessible.Chart
                    Accessible.name: qsTr("What it holds, month by month")
                }
                // 80%: where a battery is called worn
                Rectangle {
                    y: batLine.height - 2 - (80 - parent.low) / (100 - parent.low) * (batLine.height - 4)
                    width: parent.width; height: 1
                    color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.tone("none").fill
                    opacity: 0.7
                }
                Text { y: 96; text: batCard.months.length ? batCard.months[0].label : ""; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                Text { y: 96; anchors.right: parent.right; text: qsTr("now"); color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
            }
            Text {
                visible: batCard.months.length < 2
                width: parent.width
                text: qsTr("Doctor notes what it holds once a day while you look here, so a line of its past grows from now on.")
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
            Grid {
                id: batStats
                width: parent.width
                columns: 2
                columnSpacing: 8
                Stat {
                    width: (batStats.width - batStats.columnSpacing) / 2
                    name: qsTr("A year ago")
                    value: (page.battery.yearAgo === undefined ? -1 : page.battery.yearAgo) >= 0 ? qsTr("%1%").arg(page.battery.yearAgo) : qsTr("Not known yet")
                }
                Stat {
                    width: (batStats.width - batStats.columnSpacing) / 2
                    name: qsTr("Wear per month")
                    value: (page.battery.wear === undefined ? -1 : page.battery.wear) < 0 ? qsTr("Not known yet")
                           : page.battery.wear < 1 ? qsTr("under 1%") : qsTr("%1%").arg(Number(page.battery.wear).toLocaleString(Qt.locale(), "f", 1))
                }
            }
            Row {
                visible: page.battery.limitSupported === true
                width: parent.width
                spacing: 12
                Text {
                    width: parent.width - powerButton.width - 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: page.battery.limitOn ? qsTr("Charging stops at 80%, which makes it last longer.")
                                               : qsTr("Stopping the charge at 80% makes it last longer. That’s in Control Panel › Power.")
                    wrapMode: Text.Wrap
                    color: DoctorLook.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                PushButton { id: powerButton; text: qsTr("Open Power"); fontSize: 12; onClicked: Doctor.openSettings("power") }
            }
        }
    }

    Text {
        width: page.contentWidth
        text: qsTr("Disk health already reads the disks every 10 minutes; Doctor shows its report and says what to do. The battery is read only while you look.")
        wrapMode: Text.Wrap
        color: DoctorLook.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }

    // ---- why an early warning matters ----
    Sheet {
        id: why
        parent: page
        title: qsTr("Why it matters")
        text: qsTr("A disk sets aside a part that it can’t trust any more, and uses a spare one instead. A few, once, is normal. More every week is how a disk starts to fail.")
        sheetWidth: 560
        Column {
            width: parent ? parent.width : 0
            spacing: 10
            Repeater {
                model: [
                    qsTr("It still works, and nothing is lost now. There’s time to act, but not to wait."),
                    qsTr("A second copy first: a backup to another drive, or the files you can’t lose copied elsewhere."),
                    qsTr("Then plan a new drive. Disk health keeps watching, and tells you if it gets worse.")
                ]
                delegate: Row {
                    required property string modelData
                    width: parent.width
                    spacing: 10
                    PathIcon { size: 16; path: DoctorLook.icons.check; color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.hues.disk.ink; y: 1 }
                    Text { width: parent.width - 26; text: modelData; wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15 }
                }
            }
        }
        buttons: [
            PushButton { text: qsTr("Close"); primary: true; onClicked: why.close() }
        ]
    }
}
