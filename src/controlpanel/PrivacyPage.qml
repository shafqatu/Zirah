import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Privacy (the canvas board "Control Panel: hardware and
// system"): what Zirah sends about how you use it (nothing, said plainly);
// the camera, microphone, screen and location at a glance, with the camera
// and microphone off for every app at a switch; today's timeline of which
// apps used them and when; and the recent-files list some apps keep. With
// problem reports in this Zirah, their card comes first (ProblemReportsCard).
Column {
    id: page
    property var host
    spacing: 14
    // What's still going is read again every minute only while this page is open
    Component.onCompleted: PrivacyCenter.watching = true
    Component.onDestruction: PrivacyCenter.watching = false
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: Paint.hue("#D97706", t, c)
    readonly property bool micOn: Appearance.prefs["privacy.mic"] !== false
    property string period: "today"
    readonly property var colours: ({ camera: "#0EA5E9", mic: "#F43F5E", screen: "#8B5CF6", location: "#22C55E" })
    function tone(what) { return page.c.mono ? page.c.text : page.colours[what] }

    component Glyph: Shape {
        property string d
        property color ink
        property real px: 19
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }
    readonly property var paths: ({
        camera: "M3 7h12v10H3z M15 10l6-3v10l-6-3",
        mic: "M12 3a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M5 11a7 7 0 0 0 14 0 M12 18v3",
        screen: "M3 4h18v12H3z M8 20h8 M12 16v4",
        location: "M12 21s-7-6.3-7-11.5a7 7 0 0 1 14 0C19 14.7 12 21 12 21z M12 7.5a2 2 0 1 0 0 4a2 2 0 1 0 0-4z" })

    Text {
        visible: PrivacyCenter.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: PrivacyCenter.error
        color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }

    // ---- What Zirah sends ---------------------------------------------------
    PageHero {
        width: parent.width
        hue: "#D97706"
        padding: 16
        Row {
            id: heroRow
            width: parent.width
            spacing: 16
            // (all three tiles wider when a word wouldn't fit even in smaller letters: never broken in two)
            FontMetrics { id: countMetrics; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
            FontMetrics { id: countSmall; font.family: page.t.font; font.pixelSize: Theme.fs(8.5) }
            function longest(words) { return Math.max(1, ...words.split(/\s+/).map(w => countMetrics.advanceWidth(w))) }
            function longestSmall(words) { return Math.max(1, ...words.split(/\s+/).map(w => countSmall.advanceWidth(w))) }
            // (measured at the smallest letters themselves: letters don't shrink evenly)
            readonly property real tileW: Math.max(92, Math.ceil(Math.max(longestSmall(qsTr("usage reports sent")), longestSmall(qsTr("crash reports sent")), longestSmall(qsTr("problem report sent")),
                                                                  longestSmall(qsTr("advertising IDs kept")))) + 16)
            Shape {
                width: 54; height: 60
                anchors.verticalCenter: parent.verticalCenter
                preferredRendererType: Shape.CurveRenderer
                ShapePath { fillColor: page.hue.soft; strokeColor: page.hue.mid; strokeWidth: 2; PathSvg { path: "M27 3l22 8v16c0 14-9.5 25-22 30C14.5 52 5 41 5 27V11z" } }
                ShapePath { fillColor: page.c.mono ? page.c.bg : "#FFFFFF"; strokeColor: page.hue.ink; strokeWidth: 2; PathSvg { path: "M13 30s5.4-9 14-9 14 9 14 9-5.4 9-14 9-14-9-14-9z" } }
                ShapePath { fillColor: page.hue.ink; strokeColor: "transparent"; PathSvg { path: "M27 25.5a4.5 4.5 0 1 0 0 9a4.5 4.5 0 1 0 0-9z" } }
            }
            Column {
                width: parent.width - 54 - 4 * 16 - 3 * heroRow.tileW      // the drawing, four gaps and three tiles
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Zirah sends nothing about how you use it"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap
                       // With problem reports in this Zirah: they go only as chosen below (src/problems)
                       text: ProblemReports.available ? qsTr("Problem reports go only the way you chose below.")
                                                      : qsTr("No usage reports, no crash uploads, no advertising ID. What this page shows never leaves this computer.")
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            }
            Repeater {
                model: [{ n: 0, label: qsTr("usage reports sent") },
                        // (one, and every other number in the words of each language: "2 zgłoszenia", "5 zgłoszeń")
                        ProblemReports.available ? { n: ProblemReports.sentEver, label: ProblemReports.sentEver === 1 ? qsTr("problem report sent")
                                                                                      : qsTr("problem reports sent", "beside a number", ProblemReports.sentEver) }
                                                 : { n: 0, label: qsTr("crash reports sent") },
                        { n: 0, label: qsTr("advertising IDs kept") }]
                delegate: Rectangle {
                    id: counter
                    required property var modelData
                    anchors.verticalCenter: parent.verticalCenter
                    // (taller for words on three lines, Arabic's; a word longer than the tile gets
                    // smaller letters, not broken in two)
                    width: heroRow.tileW; height: Math.max(70, nums.implicitHeight + 12)
                    radius: page.c.itemRadius
                    color: page.c.mono ? page.c.bg : page.c.card
                    border.width: 1; border.color: page.c.mono ? page.c.text : page.hue.line
                    readonly property real longestWord: heroRow.longest(String(counter.modelData.label))
                    Column {
                        id: nums
                        anchors.centerIn: parent
                        width: parent.width - 10
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.n; color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.Bold }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: modelData.label; color: page.c.muted; font.family: page.t.font
                               font.pixelSize: Math.max(Theme.fs(8.5), Math.min(Theme.fs(10.5), Math.floor(Theme.fs(10.5) * (width - 3) / counter.longestWord))) }
                    }
                }
            }
        }
    }

    // ---- Problem reports (src/problems): only while this Zirah has a report server
    Loader {
        active: ProblemReports.available
        visible: active
        width: parent.width
        sourceComponent: ProblemReportsCard { width: parent ? parent.width : 0; host: page.host }
    }

    // ---- At a glance ---------------------------------------------------------
    Grid {
        width: parent.width
        columns: 4
        spacing: 10
        Repeater {
            model: [
                { what: "camera", name: qsTr("Camera"), toggle: true, on: PrivacyCenter.cameraOn,
                  sub: PrivacyCenter.cameraOn ? (PrivacyCenter.lastUse.camera ? qsTr("Last used by %1.").arg(PrivacyCenter.lastUse.camera) : qsTr("No app has used it this week.")) + " " + qsTr("Off: no app can use it.")
                                              : qsTr("Off for every app, until you turn it back on.") },
                { what: "mic", name: qsTr("Microphone"), toggle: true, on: page.micOn,
                  sub: page.micOn ? (PrivacyCenter.lastUse.mic ? qsTr("Last used by %1.").arg(PrivacyCenter.lastUse.mic) : qsTr("No app has used it this week.")) + " " + qsTr("Off: apps hear silence.")
                                  : qsTr("Off: apps that listen hear silence. The top bar still shows when one tries.") },
                { what: "screen", name: qsTr("Your screen"), toggle: false, on: false,
                  sub: qsTr("Apps ask each time, and the top bar shows it while it lasts.") },
                { what: "location", name: qsTr("Location"), toggle: false, on: false,
                  sub: qsTr("Zirah has no location service; websites can still guess from your internet address.") }]
            delegate: Card {
                id: dev
                required property var modelData
                width: (parent.width - 30) / 4
                padding: 12
                spacing: 8
                Item {
                    width: parent.width; height: 38
                    Rectangle {
                        width: 38; height: 38; radius: page.c.square ? 0 : 19
                        color: page.c.mono ? page.c.bg : Paint.mix(page.colours[dev.modelData.what], page.c.card, 0.85)
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        Glyph { anchors.centerIn: parent; d: page.paths[dev.modelData.what]; ink: page.c.mono ? page.c.text : Paint.mix(page.colours[dev.modelData.what], "#0F172A", 0.25) }
                    }
                    Toggle {
                        visible: dev.modelData.toggle
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        name: dev.modelData.name
                        enabled: !PrivacyCenter.busy
                        checked: dev.modelData.on
                        onToggled: (on) => dev.modelData.what === "camera" ? PrivacyCenter.setCamera(on) : ControlPanel.setPref("privacy.mic", on)
                    }
                    Text {
                        visible: dev.modelData.what === "screen"
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Who may…"); color: page.c.accent; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                        MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: if (page.host) page.host.open("screenshot")
                                    Accessible.role: Accessible.Link; Accessible.name: qsTr("Which apps may see your screen") }
                    }
                }
                Text { text: dev.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: dev.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
    }

    // ---- The camera: who may use it (CameraPrivacy.qml) -------------------------
    CameraPrivacy { width: parent.width; host: page.host }

    // ---- Used today / this week ----------------------------------------------
    Card {
        width: parent.width
        padding: 16
        spacing: 10
        Item {
            width: parent.width; height: 28
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Text { id: usedTitle; text: page.period === "today" ? qsTr("Used today") : qsTr("Used in the last 7 days"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text { anchors.baseline: usedTitle.baseline; text: qsTr("Which apps used them, and when"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            Segmented {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                itemHeight: 24; fontSize: 11
                options: [{ value: "today", label: qsTr("Today") }, { value: "week", label: qsTr("Last 7 days") }]
                current: page.period
                onPicked: (v) => page.period = v
            }
        }
        // Today: a lane each, across the day
        Column {
            visible: page.period === "today"
            width: parent.width
            spacing: 6
            Repeater {
                model: [{ what: "camera", name: qsTr("Camera") }, { what: "mic", name: qsTr("Microphone") }, { what: "screen", name: qsTr("Screen") }]
                delegate: Item {
                    id: lane
                    required property var modelData
                    readonly property var uses: PrivacyCenter.today.filter((u) => u.what === modelData.what)
                    width: parent.width; height: 30
                    Row {
                        width: 100; anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Glyph { anchors.verticalCenter: parent.verticalCenter; px: 14; d: page.paths[lane.modelData.what]; ink: page.c.muted }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: lane.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    Rectangle {
                        id: track
                        x: 100; width: parent.width - 100; height: parent.height
                        radius: page.c.itemRadius
                        color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.04)
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        Repeater {
                            model: 7
                            delegate: Rectangle { required property int index; x: track.width * (index + 1) / 8; width: 1; height: track.height; color: page.c.divider; opacity: 0.6 }
                        }
                        Repeater {
                            model: lane.uses
                            delegate: Item {
                                id: use
                                required property var modelData
                                required property int index
                                readonly property real x0: track.width * modelData.from
                                readonly property int w: Math.max(5, Math.round(track.width * (modelData.to - modelData.from)))
                                // A label beside the bar: after it, or before it when the next use is close
                                readonly property bool labelLeft: index + 1 < lane.uses.length && lane.uses[index + 1].from - modelData.to < 0.12
                                Rectangle { x: use.x0; y: 7; width: use.w; height: 16; radius: page.c.square ? 0 : 2; color: page.tone(lane.modelData.what) }
                                Text {
                                    y: 7; height: 16; verticalAlignment: Text.AlignVCenter
                                    x: use.labelLeft ? use.x0 - width - 4 : use.x0 + use.w + 5
                                    text: use.modelData.app + (use.modelData.minutes >= 2 ? " · " + qsTr("%1 min").arg(use.modelData.minutes) : "") + (use.modelData.now ? " · " + qsTr("now") : "")
                                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                        }
                        Text {
                            visible: lane.uses.length === 0
                            x: 10; anchors.verticalCenter: parent.verticalCenter
                            text: lane.modelData.what === "screen" ? qsTr("Not shared or recorded today") : qsTr("Not used today")
                            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                        }
                        // Now
                        Rectangle {
                            readonly property real frac: { const d = new Date(); return (d.getHours() * 60 + d.getMinutes()) / 1440 }
                            x: track.width * frac - 1; y: -3; width: 2; height: track.height + 6
                            color: page.c.mono ? page.c.text : page.c.accent
                        }
                    }
                }
            }
            Item {
                width: parent.width; height: 14
                Repeater {
                    model: [0, 3, 6, 9, 12, 15, 18, 21, 24]
                    delegate: Text {
                        required property int modelData
                        readonly property real tw: parent.width - 100
                        x: 100 + (modelData === 0 ? 0 : modelData === 24 ? tw - width : tw * modelData / 24 - width / 2)
                        text: String(modelData).padStart(2, "0") + ":00"
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10)
                    }
                }
            }
        }
        // The week: each app, what it used, how long altogether
        Column {
            visible: page.period === "week"
            width: parent.width
            Text {
                visible: PrivacyCenter.week.length === 0
                text: qsTr("No app used the camera, the microphone or your screen in the last 7 days.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
            }
            Repeater {
                model: PrivacyCenter.week
                delegate: Item {
                    required property var modelData
                    required property int index
                    width: parent.width; height: 40
                    Rectangle { visible: index > 0; width: parent.width; height: 1; color: page.c.divider }
                    Glyph { x: 4; anchors.verticalCenter: parent.verticalCenter; px: 16; d: page.paths[modelData.what] || ""; ink: page.tone(modelData.what) }
                    Text { x: 32; anchors.verticalCenter: parent.verticalCenter; text: modelData.app; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                    Text {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: (modelData.times === 1 ? qsTr("once") : qsTr("%1 times").arg(modelData.times)) + " · " + qsTr("%1 min in all").arg(modelData.minutes) + " · " + qsTr("last %1").arg(modelData.last)
                        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
        }
    }

    // ---- History -------------------------------------------------------------
    Card {
        width: parent.width
        SettingRow {
            title: qsTr("Remember files you open")
            subtitle: qsTr("For the “Recent” lists of apps that keep one, like Firefox’s file dialog. Forgotten after 30 days.")
            Toggle { name: qsTr("Remember files you open"); checked: PrivacyCenter.rememberRecent; onToggled: (on) => PrivacyCenter.setRememberRecent(on) }
        }
        SettingRow {
            title: qsTr("Recent files")
            subtitle: PrivacyCenter.recentCount === 0 ? qsTr("None remembered right now") : PrivacyCenter.recentCount === 1 ? qsTr("1 file remembered") : qsTr("%1 files remembered").arg(PrivacyCenter.recentCount)
            divider: false
            PushButton { text: qsTr("Clear now"); enabled: PrivacyCenter.recentCount > 0; onClicked: PrivacyCenter.clearRecent() }
        }
    }
}
