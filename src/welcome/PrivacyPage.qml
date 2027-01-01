import QtQuick
import Zirah.Ui
import Zirah.Welcome

// Step 7, Privacy, as the board has it: what Zirah sends (nothing, said
// plainly, with the counts Control Panel › Privacy shows), the camera and
// the microphone (the same switches as Control Panel › Privacy), whether
// Zirah looks for firmware updates ("Once a day" picked; the same choice as
// Updates & Recovery's firmware card); and what's always on, for the camera,
// microphone and screen. With problem reports in this Zirah (src/problems),
// their choice comes first as the board ReportsAround draws it (ask each time,
// by themselves, don't ask), the camera and microphone beside each other under
// it, then firmware; "always on" makes room for them.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var h: host || ({})
    readonly property color amber: "#D97706"
    readonly property var hh: Look.hero(amber)
    readonly property var pr: Welcome.problemReports
    readonly property bool reports: pr.on === true
    property string sheet: ""            // "sent" or "privacy": shown over the page

    component RowIcon: IconBox {
        property color hue: "#22C55E"
        width: 36; height: 36; iconSize: 18
        color: Look.mono ? Look.paper : Look.dk ? Look.alpha(hue, 0.2) : Look.hue(hue).soft
        ink: Look.hue(hue).ink
    }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        StepHeader {
            id: header
            width: parent.width
            eyebrow: page.host ? page.host.stepText("privacy") : ""
            title: qsTr("Your privacy")
            sub: qsTr("What leaves this computer, and what apps may know.")
        }

        Hero {
            id: hero
            y: header.height + (page.reports ? 12 : 16)
            width: parent.width
            // (taller when its words need it: German's heading takes three lines beside the counters)
            height: Math.max(page.reports ? 104 : 128, heroWords.implicitHeight + 24, counters.implicitHeight + 24)
            hue: page.amber
            Rectangle {
                x: 20; anchors.verticalCenter: parent.verticalCenter
                width: page.reports ? 64 : 72; height: width; radius: Look.square ? 0 : width / 2
                color: Look.mono ? Look.paper : Look.hue(page.amber).soft
                border.width: 1; border.color: Look.mono ? Look.ink : page.hh.line
                PathIcon {
                    anchors.centerIn: parent
                    size: 40; lineWidth: 1.8
                    path: "M12 3l7 3v5c0 4.5-3 8.5-7 10c-4-1.5-7-5.5-7-10V6z M8 12s1.6-2.6 4-2.6 4 2.6 4 2.6-1.6 2.6-4 2.6S8 12 8 12z M12 11.4h.01"
                    color: page.hh.ink
                }
            }
            Column {
                id: heroWords
                x: page.reports ? 100 : 110; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - counters.width - 16 - 30
                spacing: 4
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: qsTr("Nothing about how you use this computer is sent to us")
                    color: page.k.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    lineHeight: 1.2
                    text: qsTr("No usage tracking and no ads. The only automatic connections are the checks for updates, and Security Center lists them.")
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Row {
                id: counters
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                // (a word longer than a counter, German's "Nutzungsberichte", gets smaller letters, and
                // all three counters get wider if even those don't fit: never a word broken in two)
                readonly property var labels: [qsTr("usage reports sent"), page.reports ? qsTr("problem reports sent") : qsTr("crash reports sent"), qsTr("advertising IDs kept")]
                FontMetrics { id: countMetrics; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                FontMetrics { id: countSmall; font.family: Theme.t.font; font.pixelSize: Theme.fs(8.5) }
                function longest(words) { return Math.max(1, ...words.split(/\s+/).map(w => countMetrics.advanceWidth(w))) }
                // (measured at the smallest letters themselves: letters don't shrink evenly)
                readonly property real tileW: Math.max(88, Math.ceil(Math.max(...labels.map(l => Math.max(...l.split(/\s+/).map(w => countSmall.advanceWidth(w)))))) + 16)
                Repeater {
                    model: counters.labels
                    delegate: Rectangle {
                        id: counter
                        required property string modelData
                        width: counters.tileW; height: Math.max(page.reports ? 70 : 76, nums.implicitHeight + 12)   // Mono's wider letters wrap to three lines
                        radius: page.k.ir
                        color: page.hh.chip
                        border.width: 1; border.color: page.hh.chipBorder
                        readonly property real longestWord: counters.longest(counter.modelData)
                        Column {
                            id: nums
                            anchors.centerIn: parent
                            width: parent.width - 10
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: "0"; color: page.hh.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.Bold }
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: counter.modelData
                                   color: page.k.muted; font.family: Theme.t.font
                                   font.pixelSize: Math.max(Theme.fs(8.5), Math.min(Theme.fs(10.5), Math.floor(Theme.fs(10.5) * (width - 3) / counter.longestWord))) }
                        }
                    }
                }
            }
        }

        // The three choices
        Tile {
            id: choices
            visible: !page.reports
            y: hero.y + hero.height + 14
            width: parent.width
            height: 210
            big: true
            CameraRow { x: 16; y: 0; width: parent.width - 32 }
            Rectangle { x: 16; y: 70; width: parent.width - 32; height: 1; color: page.k.line }
            MicRow { x: 16; y: 70; width: parent.width - 32 }
            Rectangle { x: 16; y: 140; width: parent.width - 32; height: 1; color: page.k.line }
            FirmwareRow { x: 16; y: 140; width: parent.width - 32 }
        }

        // ---- Problem reports (the board ReportsAround, "Welcome") -------------------
        Tile {
            id: reportsTile
            visible: page.reports
            y: hero.y + hero.height + 12
            width: parent.width
            height: reportsCol.implicitHeight + 26
            big: true
            edge: Look.mono ? Look.ink : Theme.t.accent
            edgeWidth: 2
            Column {
                id: reportsCol
                x: 16; y: 13
                width: parent.width - 32
                spacing: 10
                Item {
                    width: parent.width
                    height: Math.max(36, reportsHead.implicitHeight)
                    RowIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        hue: Theme.t.accent
                        path: "M6 3h8l4 4v14H6z M14 3v4h4 M9 11h6 M9 14.5h6 M9 18h4"
                    }
                    Column {
                        id: reportsHead
                        x: 48; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - links.width - 12
                        spacing: 2
                        Row {
                            spacing: 8
                            Text { text: qsTr("When an app stops by mistake"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold }
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: newText.implicitWidth + 10; height: 17; radius: page.k.boxR
                                color: Look.mono ? Look.paper : Qt.alpha(Theme.t.accent, 0.14)
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                Text { id: newText; anchors.centerIn: parent; text: qsTr("NEW"); color: Look.mono ? Look.ink : Theme.t.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold }
                            }
                        }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Reports help fix the fault. You choose if they go, and how."); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                    }
                    Row {
                        id: links
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        WordLink { text: qsTr("What’s sent"); onClicked: page.sheet = "sent" }
                        Text { text: "·"; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                        WordLink { text: qsTr("Privacy"); onClicked: page.sheet = "privacy" }
                    }
                }
                // Ask (picked), by themselves, don't ask
                Row {
                    id: ways
                    width: parent.width
                    spacing: 10
                    readonly property real tall: Math.max(askWay.implicitHeight, itselfWay.implicitHeight, neverWay.implicitHeight)
                    Way { id: askWay; value: "ask"; width: (ways.width - 20) * 0.28; height: ways.tall
                          title: qsTr("Ask me each time"); text: qsTr("A card asks, and shows you the report first. Nothing goes without your yes.")
                          pic: "M10 12h44v26H10z M10 18h44 M16 26h20 M16 31h14 M40 30h10v6H40z" }
                    Way { id: itselfWay; value: "itself"; width: (ways.width - 20) * 0.42; height: ways.tall
                          title: qsTr("Send them by themselves")
                          text: qsTr("When an app stops by mistake, Zirah sends where it failed, the Zirah version and your computer’s chip, graphics and memory. Never your files, your words, names or internet address. Kept 90 days, then deleted. You can turn this off at any time.")
                          pic: "M10 12h44v26H10z M18 25l8 6 16-12 M48 6l6 6-6 6" }
                    Way { id: neverWay; value: "never"; width: (ways.width - 20) * 0.30; height: ways.tall
                          title: qsTr("Don’t ask"); text: qsTr("Nothing is sent. Console still keeps what happened, here on this computer.")
                          pic: "M10 12h44v26H10z M24 20l16 12 M40 20L24 32" }
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Under 16? Ask a parent or guardian before you pick “by themselves”."); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
        }

        // The camera and the microphone beside each other, then firmware
        Row {
            id: devices
            visible: page.reports
            y: reportsTile.y + reportsTile.height + 10
            width: parent.width
            spacing: 10
            Tile { width: (parent.width - 10) / 2; height: 64; CameraRow { x: 14; width: parent.width - 28; height: 64 } }
            Tile { width: (parent.width - 10) / 2; height: 64; MicRow { x: 14; width: parent.width - 28; height: 64 } }
        }

        Tile {
            visible: page.reports
            y: devices.y + devices.height + 10
            width: parent.width
            height: 64
            FirmwareRow { x: 14; width: parent.width - 28; height: 64 }
        }

        // Always on, whatever is chosen
        Text {
            id: alwaysTitle
            visible: !page.reports
            y: choices.y + choices.height + 16
            text: qsTr("Always on, at both levels")
            color: page.k.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }

        Row {
            visible: !page.reports
            y: alwaysTitle.y + alwaysTitle.height + 8
            width: parent.width
            spacing: 10
            Repeater {
                model: [["#0EA5E9", "M3 7h12v10H3z M15 10l6-3v10l-6-3", qsTr("Camera"), qsTr("Apps ask first; a light shows while it’s on.")],
                        ["#F43F5E", "M12 3a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M5 11a7 7 0 0 0 14 0 M12 18v3", qsTr("Microphone"), qsTr("Apps ask first; a light shows while it listens.")],
                        ["#8B5CF6", "M3 4h18v12H3z M8 20h8 M12 16v4", qsTr("Your screen"), qsTr("Recording or sharing it asks, every time.")]]
                delegate: Tile {
                    id: always
                    required property var modelData
                    width: (parent.width - 20) / 3; height: 62
                    RowIcon {
                        x: 12; anchors.verticalCenter: parent.verticalCenter
                        width: 32; height: 32; iconSize: 16
                        hue: always.modelData[0]
                        path: always.modelData[1]
                    }
                    Column {
                        x: 54; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 64
                        spacing: 1
                        Text { text: always.modelData[2]; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: always.modelData[3]
                               color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }
    }

    // The camera
    component CameraRow: Item {
        height: 70
        RowIcon {
            anchors.verticalCenter: parent.verticalCenter
            hue: "#0EA5E9"
            path: "M4 7h3l2-2h6l2 2h3v12H4z M12 10a3 3 0 1 0 0 6a3 3 0 1 0 0-6z"
        }
        Column {
            x: 50; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 60
            spacing: 2
            Text { text: qsTr("Camera"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: page.h.camera !== false ? qsTr("Apps ask before they use it, and a light shows while one does.") : qsTr("Off: no app can use it, until you turn it on in Control Panel › Privacy.")
                   color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
        Toggle {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            name: qsTr("Camera")
            checked: page.h.camera !== false
            onToggled: (on) => page.host.camera = on
        }
    }

    // The microphone
    component MicRow: Item {
        height: 70
        RowIcon {
            anchors.verticalCenter: parent.verticalCenter
            hue: "#F97316"
            path: "M12 3a3 3 0 0 1 3 3v6a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M5 11a7 7 0 0 0 14 0 M12 18v3"
        }
        Column {
            x: 50; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 60
            spacing: 2
            Text { text: qsTr("Microphone"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: page.h.mic !== false ? qsTr("Apps ask before they listen, and a light shows while one does.") : qsTr("Off: apps hear silence, until you turn it on in Control Panel › Privacy.")
                   color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
        Toggle {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            name: qsTr("Microphone")
            checked: page.h.mic !== false
            onToggled: (on) => page.host.mic = on
        }
    }

    // Firmware updates: the parts' makers' fixes, from the LVFS's public list
    component FirmwareRow: Item {
        height: 70
        RowIcon {
            anchors.verticalCenter: parent.verticalCenter
            hue: "#D97706"
            path: "M8 8h8v8H8z M5 5h14v14H5z M9 2v3 M15 2v3 M9 19v3 M15 19v3 M2 9h3 M2 15h3 M19 9h3 M19 15h3"
        }
        Column {
            x: 50; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - firmwareChoice.width - 16
            spacing: 2
            Text { text: qsTr("Firmware updates"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap
                   text: page.h.firmware === "never" ? qsTr("Off: Zirah never looks. You can turn it on in Control Panel › Updates & Recovery.")
                         : page.h.firmware === "manual" ? qsTr("Zirah looks at the makers’ public list only when you press Look now.")
                         : qsTr("Zirah fetches the makers’ public list (the LVFS); which parts you have is never sent.")
                   color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
        Segmented {
            id: firmwareChoice
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            options: [{ label: qsTr("Once a day"), value: "daily" }, { label: qsTr("When I ask"), value: "manual" }, { label: qsTr("Never"), value: "never" }]
            current: page.h.firmware || "daily"
            onPicked: (v) => page.host.firmware = v
            Accessible.name: qsTr("Look for firmware updates")
        }
    }

    component WordLink: Text {
        id: wl
        signal clicked()
        color: Look.mono ? Look.ink : Theme.t.accent
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        font.underline: Look.mono || wlMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: wl.clicked()
        MouseArea { id: wlMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: wl.clicked() }
    }
    // One way reports may go: its picture, its name, a round mark, what it means
    component Way: Rectangle {
        id: way
        property string value
        property string title
        property string text
        property string pic
        readonly property bool on: (page.h.problems || "ask") === value
        implicitHeight: wayCol.implicitHeight + 24
        radius: page.k.ir
        color: on ? page.k.accSoft : page.k.card
        border.width: on ? 2 : 1
        border.color: on ? (Look.mono ? Look.ink : Theme.t.accent) : page.k.cardBorder
        Column {
            id: wayCol
            x: 12; y: 12
            width: parent.width - 24
            spacing: 8
            Item {
                width: parent.width
                height: 44
                Rectangle {
                    id: picBox
                    width: 64; height: 44; radius: page.k.boxR
                    color: way.on ? (Look.mono ? Look.ink : Theme.t.accent) : page.k.track
                    // (the board's pictures are drawn in a 64 × 44 box: at size 20 they come out 53 × 37)
                    PathIcon { x: 5; y: 3; size: 20; lineWidth: 2.4; path: way.pic; color: way.on ? "#FFFFFF" : page.k.muted }
                }
                Text {
                    x: picBox.width + 10; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 26
                    wrapMode: Text.Wrap
                    text: way.title
                    color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                }
                Rectangle {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: 18; height: 18; radius: 9
                    color: Look.mono ? Look.paper : page.k.card
                    border.width: way.on ? 5 : 1.5
                    border.color: way.on ? (Look.mono ? Look.ink : Theme.t.accent) : page.k.cardBorder
                }
            }
            Text { width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1; text: way.text; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.host.problems = way.value }
        Accessible.role: Accessible.RadioButton
        Accessible.name: way.title
        Accessible.description: way.text
        Accessible.checked: way.on
        Accessible.onPressAction: page.host.problems = way.value
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M12 3l7 3v5c0 4.5-3 8.5-7 10c-4-1.5-7-5.5-7-10V6z"
        text: qsTr("More in Control Panel › Privacy: which apps used what, and when.")
        Btn { text: qsTr("Back"); onClicked: page.host.back() }
        Btn { text: qsTr("Continue"); kind: "primary"; pad: 26; onClicked: page.host.next() }
    }

    // What's sent by itself, and what's kept and why: over the page
    Rectangle {
        visible: page.sheet !== ""
        anchors.fill: parent
        z: 50
        radius: page.k.r
        color: Look.mono ? Qt.rgba(1, 1, 1, 0.85) : Look.dk ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.28)
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: page.sheet = ""; onWheel: (w) => w.accepted = true }
        Tile {
            id: sheetTile
            anchors.centerIn: parent
            width: Math.min(parent.width - 40, 720)
            height: Math.min(parent.height - 30, sheetCol.implicitHeight + 40)
            big: true
            color: Look.mono ? Look.paper : Theme.t.popSolid
            MouseArea { anchors.fill: parent }
            Flickable {
                id: sheetFlick
                anchors.fill: parent
                anchors.margins: 20
                contentWidth: width; contentHeight: sheetCol.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                interactive: contentHeight > height
                Column {
                    id: sheetCol
                    width: sheetFlick.width
                    spacing: 12
                    Text { width: parent.width; wrapMode: Text.Wrap; font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold; color: page.k.text
                           text: page.sheet === "privacy" ? qsTr("Problem reports: what we keep, and why") : qsTr("What’s sent by itself") }
                    Text { width: parent.width; wrapMode: Text.Wrap; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); color: page.k.muted
                           text: page.sheet === "privacy" ? qsTr("For reports you send, and the ones sent by themselves.") : qsTr("Only when Zirah, or one of Zirah’s own apps, stops by mistake.") }
                    ReportsSent { visible: page.sheet === "sent"; width: parent.width }
                    ReportsPrivacy { visible: page.sheet === "privacy"; width: parent.width; columns: width > 600 ? 2 : 1; blanks: page.pr.blanks || ({}) }
                    Item {
                        width: parent.width; height: 36
                        Btn { anchors.right: parent.right; text: qsTr("Done"); kind: "primary"; onClicked: page.sheet = "" }
                    }
                }
            }
            ScrollBar { visible: sheetFlick.interactive; flickable: sheetFlick; anchors { right: parent.right; rightMargin: 4; top: parent.top; topMargin: 8; bottom: parent.bottom; bottomMargin: 8 } }
        }
    }
}
