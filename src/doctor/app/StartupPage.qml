import QtQuick
import Zirah.Ui

// Start-up (board DoctorMain, startup()): how long the last start took, step
// by step; the last ten starts and why they got slower; a network drive the
// start waits for ("Don't wait for it"); what took longest; and the apps that
// start when you sign in, with Control Panel › Software's own switches.
DocPage {
    id: page
    title: StartupCheck.known ? StartupCheck.latest.title : qsTr("Start-up")
    text: StartupCheck.known ? StartupCheck.latest.text
                             : qsTr("Zirah notes how long each start takes, a few minutes after you sign in.")
    move: "reads"

    Component.onCompleted: StartupCheck.refresh()

    readonly property var latest: StartupCheck.latest
    readonly property real contentWidth: Math.min(page.innerWidth, 1300)
    // Two columns when there are starts to show beside the sign-in apps, and room
    readonly property bool wide: contentWidth >= 820 && StartupCheck.known

    // The step bar's parts: each as wide as its share, none narrower than its words
    function stepWidths(steps, room) {
        const least = Theme.fs(100)
        let total = 0
        for (const s of steps) total += s.ms
        if (total <= 0 || steps.length === 0) return []
        let widths = steps.map(s => Math.max(least, room * s.ms / total))
        // Take what the narrow ones added back from the wide ones
        const over = widths.reduce((a, b) => a + b, 0) - room
        if (over > 0) {
            const wideOnes = widths.reduce((a, w) => a + (w > least ? w - least : 0), 0)
            widths = widths.map(w => w > least && wideOnes > 0 ? w - over * (w - least) / wideOnes : w)
        }
        return widths
    }

    // ---- small pieces ----
    component Bold: Text {
        color: DoctorLook.text
        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
    }
    component Muted: Text {
        wrapMode: Text.Wrap
        color: DoctorLook.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
    }
    component Link: Text {
        id: link
        signal activated()
        color: DoctorLook.accent
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        font.underline: linkMouse.containsMouse || activeFocus
        Accessible.role: Accessible.Link
        Accessible.name: text
        activeFocusOnTab: true
        Keys.onReturnPressed: activated()
        Keys.onSpacePressed: activated()
        MouseArea { id: linkMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: link.activated() }
    }

    // ---- nothing noted yet ----
    DocCard {
        visible: !StartupCheck.known
        width: page.contentWidth
        area: "startup"
        Row {
            width: parent.width
            spacing: 12
            AreaIcon { area: "startup"; size: 34 }
            Column {
                width: parent.width - 46
                spacing: 3
                Bold { width: parent.width; wrapMode: Text.Wrap; text: StartupCheck.reading ? qsTr("Reading how the computer started…") : qsTr("No start is noted yet") }
                Muted {
                    visible: !StartupCheck.reading
                    width: parent.width
                    text: qsTr("After the next start, this page shows how long it took and what took longest; after a few, whether starts are getting slower.")
                }
            }
        }
    }

    // ---- this morning, step by step ----
    DocCard {
        id: stepsCard
        visible: StartupCheck.known && (page.latest.steps || []).length > 0
        width: page.contentWidth
        padding: 14
        spacing: 10
        SectionHead {
            text: page.latest.part || ""
            note: page.latest.version ? qsTr("Zirah %1").arg(page.latest.version) : ""
        }
        Row {
            id: stepRow
            width: parent.width
            height: 40
            spacing: 3
            readonly property var steps: page.latest.steps || []
            readonly property var widths: page.stepWidths(steps, width - spacing * Math.max(0, steps.length - 1))
            Repeater {
                model: stepRow.steps
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    readonly property var hue: DoctorLook.hues[modelData.hue] || DoctorLook.hues.speed
                    width: stepRow.widths[index] || Theme.fs(100)
                    height: 40
                    radius: DoctorLook.square ? 0 : DoctorLook.itemR
                    color: hue.soft
                    border.width: 1
                    border.color: hue.line
                    clip: true
                    Accessible.role: Accessible.StaticText
                    Accessible.name: modelData.name + ", " + modelData.text
                    Rectangle { width: 3; height: parent.height; color: parent.hue.fill }
                    Column {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 14
                        Text { width: parent.width; text: modelData.name; elide: Text.ElideRight; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold }
                        Text { width: parent.width; text: modelData.text; elide: Text.ElideRight; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }
        Muted {
            visible: page.latest.signinKnown === false
            width: parent.width
            text: qsTr("How long signing in took isn’t known for this start, so it isn’t counted.")
        }
    }

    // ---- two columns: the starts and the drive on the left, the sign-in apps on the right ----
    Item {
        id: columns
        width: page.contentWidth
        height: page.wide ? Math.max(startsSide.height, appsSide.height) : startsSide.height + 14 + appsSide.height

        Column {
            id: startsSide
            width: page.wide ? 300 : columns.width
            spacing: 12

            // The last ten starts
            DocCard {
                visible: StartupCheck.known
                padding: 14
                spacing: 8
                Accessible.role: Accessible.Chart
                Accessible.name: chartTitle.text + ". " + StartupCheck.slower
                Bold {
                    id: chartTitle
                    readonly property int n: StartupCheck.history.length
                    text: n === 1 ? qsTr("The last start") : qsTr("The last %n starts", "", n)
                }
                Row {
                    id: bars
                    width: parent.width
                    height: 156
                    spacing: 5
                    readonly property int n: StartupCheck.history.length
                    readonly property real most: {
                        let m = 1
                        for (const h of StartupCheck.history) m = Math.max(m, h.seconds)
                        return m
                    }
                    Repeater {
                        model: StartupCheck.history
                        delegate: Item {
                            id: day
                            required property var modelData
                            required property int index
                            width: (bars.width - bars.spacing * (bars.n - 1)) / Math.max(10, bars.n)
                            height: bars.height
                            Accessible.role: Accessible.StaticText
                            Accessible.name: qsTr("%1: %2 s").arg(modelData.day).arg(modelData.seconds)
                            MouseArea { id: dayMouse; anchors.fill: parent; hoverEnabled: true }
                            HoverTip { target: day; hovered: dayMouse.containsMouse; text: day.modelData.day }
                            // Rounded at the top only: the foot of a taller one is cut off
                            Item {
                                id: bar
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: Math.max(3, day.modelData.seconds / bars.most * 130)
                                clip: true
                                Rectangle {
                                    width: parent.width
                                    height: parent.height + radius + 1
                                    radius: DoctorLook.square ? 0 : Math.min(4, DoctorLook.itemR)
                                    color: DoctorLook.mono ? (day.modelData.slow ? DoctorLook.ink : DoctorLook.paper)
                                                           : day.modelData.slow ? DoctorLook.hues.speed.fill : DoctorLook.hues.speed.soft
                                    border.width: DoctorLook.mono ? 1 : 0
                                    border.color: DoctorLook.ink
                                }
                            }
                            // The floor the bars stand on
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width + (index < bars.n - 1 ? bars.spacing : 0)
                                height: 1
                                color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.line
                            }
                            Text {
                                anchors.bottom: bar.top; anchors.bottomMargin: 3
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: day.modelData.seconds
                                color: DoctorLook.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                            }
                        }
                    }
                }
                Row {
                    width: parent.width
                    spacing: 6
                    PathIcon {
                        y: 1
                        size: 13
                        path: StartupCheck.gotSlower ? DoctorLook.icons.up : DoctorLook.icons.arrow
                        color: DoctorLook.muted
                    }
                    Muted { width: parent.width - 19; text: StartupCheck.slower }
                }
            }

            // A network drive the start waits for
            Repeater {
                model: StartupCheck.waits
                delegate: DocCard {
                    id: wait
                    required property var modelData
                    width: startsSide.width
                    tone: "warn"
                    padding: 14
                    spacing: 8
                    Accessible.role: Accessible.Grouping
                    Accessible.name: modelData.title
                    Row {
                        width: parent.width
                        spacing: 8
                        StatusIcon { tone: "warn"; size: 22 }
                        Bold { width: parent.width - 30; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap; text: wait.modelData.title }
                    }
                    Muted { width: parent.width; font.pixelSize: Theme.fs(12.5); text: wait.modelData.text }
                    PushButton {
                        text: qsTr("Don’t wait for it")
                        primary: true
                        fontSize: 12.5
                        enabled: !StartupCheck.busy
                        onClicked: StartupCheck.waitLess(wait.modelData.mount)
                    }
                    Muted { width: parent.width; text: qsTr("It still opens if it answers. Undo is in the Doctor’s log.") }
                }
            }

            // What took longest
            DocCard {
                visible: StartupCheck.slowest.length > 0
                padding: 14
                spacing: 8
                Bold { text: qsTr("What took longest") }
                Repeater {
                    model: StartupCheck.slowest
                    delegate: Column {
                        required property var modelData
                        width: parent.width
                        spacing: 4
                        Accessible.role: Accessible.StaticText
                        Accessible.name: modelData.words + ", " + modelData.text
                        Item {
                            width: parent.width; height: wordsText.implicitHeight
                            Text { id: wordsText; width: parent.width - secs.implicitWidth - 8; text: modelData.words; elide: Text.ElideRight; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                            Text { id: secs; anchors.right: parent.right; text: modelData.text; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        }
                        BarTrack { width: parent.width; thickness: 5; value: modelData.share; fill: DoctorLook.hues.speed.fill }
                    }
                }
                Muted { width: parent.width; text: qsTr("Some of these run side by side, so they don’t add up to the whole.") }
            }
        }

        // ---- start when you sign in ----
        DocCard {
            id: appsSide
            x: page.wide ? startsSide.width + 12 : 0
            y: page.wide ? 0 : startsSide.height + 14
            width: page.wide ? columns.width - startsSide.width - 12 : columns.width
            padding: 16
            spacing: 0
            SectionHead {
                text: qsTr("Start when you sign in")
                note: StartupCheck.apps.some(a => a.cost !== "") ? qsTr("processor time at the last start") : ""
            }
            Item { width: 1; height: 8 }
            Repeater {
                model: StartupCheck.apps
                delegate: Item {
                    id: row
                    required property var modelData
                    width: appsSide.width - 32
                    height: 46
                    Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
                    AppIcon {
                        id: icon
                        anchors.verticalCenter: parent.verticalCenter
                        appId: row.modelData.iconApp || row.modelData.appId
                        icon: row.modelData.icon || ""
                        size: 26
                        badge: row.modelData.box ? row.modelData.box.charAt(0).toUpperCase() : ""
                    }
                    // A helper with no icon of its own (Zirah's hardware notices, Repair Zirah): a line drawing, not an empty tile
                    PathIcon {
                        visible: !icon.illustrated && !row.modelData.icon
                        anchors.centerIn: icon
                        size: 14
                        path: DoctorLook.icons.power
                        color: DoctorLook.muted
                    }
                    Column {
                        x: icon.width + 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - cost.width - sw.width - 28
                        Text { width: parent.width; text: row.modelData.name; elide: Text.ElideRight; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text {
                            visible: text !== ""
                            width: parent.width
                            text: row.modelData.where || ""
                            elide: Text.ElideRight
                            color: DoctorLook.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                    Text {
                        id: cost
                        anchors.right: sw.left; anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.cost || ""
                        color: DoctorLook.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold
                    }
                    Toggle {
                        id: sw
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: implicitWidth; height: implicitHeight
                        checked: row.modelData.on
                        name: row.modelData.name
                        activeFocusOnTab: true
                        Keys.onSpacePressed: toggled(!checked)
                        Keys.onReturnPressed: toggled(!checked)
                        onToggled: (on) => StartupCheck.setOn(row.modelData.file, on)
                        Rectangle {   // keyboard focus
                            visible: sw.activeFocus
                            anchors.fill: parent; anchors.margins: -3
                            radius: Theme.c.square ? 0 : height / 2
                            color: "transparent"; border.width: 2; border.color: Theme.c.accent
                        }
                    }
                }
            }
            Muted {
                visible: StartupCheck.apps.length === 0 && !StartupCheck.reading
                width: parent.width
                topPadding: 8; bottomPadding: 8
                text: qsTr("Nothing starts when you sign in.")
            }
            Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
            Item {
                width: parent.width
                height: cpLink.implicitHeight + 20
                Link {
                    id: cpLink
                    y: 10
                    width: Math.min(implicitWidth, parent.width)
                    wrapMode: Text.Wrap
                    text: qsTr("The same switches as Control Panel › Software › Start when you log in.")
                    onActivated: Doctor.openSettings("software")
                }
            }
        }
    }
}
