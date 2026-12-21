import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import Zirah.Ui

// Sealing: copied, read back and compared, only then taken off, then the empty
// space. It goes on without this window.
StepPage {
    id: page
    property var win: null
    readonly property var live: Travel.live
    readonly property string at: live.step || ""
    readonly property bool working: live.working === true
    readonly property var error: !working && live.error ? live.error : null
    readonly property bool ssd: (live.disk || {}).ssd !== false
    readonly property int stage: live.phase === "packing" || !live.phase ? (at === "comparing" || at === "second" ? 2 : 1) : at === "sweeping" || live.phase === "sweeping" ? 4 : 3
    readonly property real part: live.total > 0 ? Math.max(0, Math.min(1, live.done / live.total)) : 0
    readonly property string percent: Say.digits(String(Math.floor(part * 100)))
    readonly property string place: (Travel.trip.place || "") || (win.plan.driveNow ? win.plan.driveNow.label : "")
    leastHeight: 520
    noteBad: Travel.problem !== ""
    note: Travel.problem || (live.error && !working ? "" : stage <= 2 ? (Travel.trip.placeKind === "drive" ? qsTr("Leave the drive plugged in. You can close this window: it goes on.") : qsTr("You can close this window: it goes on."))
                                         : qsTr("Every file has been compared. You can close this window: it goes on."))
    buttons: [
        PushButton { visible: page.working && page.stage <= 2; height: 32; text: page.stopping ? qsTr("Stopping…") : qsTr("Stop. Nothing has left yet"); enabled: !page.stopping; property string command: "stopSealing"; onClicked: page.win.run(command) },
        PushButton { visible: !page.working && page.stage <= 2 && page.live.phase === "packing"; height: 32; text: qsTr("Give up. Everything stays here"); property string command: "giveUp"; onClicked: page.win.run(command) },
        PushButton { visible: !page.working && page.live.phase !== undefined && page.live.phase !== ""; height: 32; primary: true; text: qsTr("Go on"); property string command: "goOn"; onClicked: page.win.run(command) }
    ]
    property bool stopping: false
    function stopNow() { stopping = true; Travel.stop() }
    onWorkingChanged: stopping = false
    function count(n) { return Number(n || 0).toLocaleString(Qt.locale(), "f", 0) }
    StepHead { step: 4; title: page.place ? qsTr("Sealing “%1”").arg(page.place) : qsTr("Sealing"); text: qsTr("Nothing leaves this computer until every file has been compared.") }
    RowLayout {
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 18
        HeroCard {
            Layout.preferredWidth: 372; Layout.maximumWidth: 372; Layout.fillHeight: true
            hue: TravelLook.house
            Column {
                anchors.centerIn: parent
                spacing: 18
                Item {
                    id: dial
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(268, page.height - 330); height: width
                    Accessible.role: Accessible.ProgressBar
                    Accessible.name: turned.text
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath { fillColor: "transparent"; strokeColor: VirusLook.mono ? VirusLook.ink : VirusLook.track; strokeWidth: 2; PathAngleArc { centerX: dial.width / 2; centerY: dial.height / 2; radiusX: dial.width * 0.46; radiusY: radiusX; startAngle: 0; sweepAngle: 360 } }
                        ShapePath {
                            fillColor: "transparent"; strokeColor: VirusLook.mono ? VirusLook.ink : VirusLook.dk ? "#60A5FA" : TravelLook.homeLine; strokeWidth: dial.width * 0.04; capStyle: ShapePath.RoundCap
                            PathAngleArc { centerX: dial.width / 2; centerY: dial.height / 2; radiusX: dial.width * 0.46; radiusY: radiusX; startAngle: -90; sweepAngle: Math.max(0.1, 360 * page.part) }
                        }
                    }
                    Door { anchors.centerIn: parent; size: Math.round(dial.width * 0.77) }
                }
                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 2
                    Line {
                        id: turned
                        anchors.horizontalCenter: parent.horizontalCenter
                        size: 24; font.weight: Font.Bold; color: TravelLook.homeInk
                        text: page.error ? (page.error.kind === "stopped" ? qsTr("Stopped") : qsTr("It can’t go on"))
                            : !page.working ? qsTr("Not finished yet")
                            : page.stage === 1 ? qsTr("%1% copied").arg(page.percent) : page.at === "second" ? qsTr("%1% on the second drive").arg(page.percent) : page.stage === 2 ? qsTr("%1% compared").arg(page.percent)
                            : page.stage === 3 ? qsTr("%1% taken off").arg(page.percent) : qsTr("%1% written over").arg(page.percent)
                    }
                    Line { anchors.horizontalCenter: parent.horizontalCenter; size: 12.5; soft: true; text: page.working ? (page.live.secondsLeft ? Travel.timeText(page.live.secondsLeft) : " ") : "" ; visible: text !== "" }
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true; Layout.fillHeight: true
            spacing: 14
            PlainCard {
                visible: page.error !== null
                Layout.fillWidth: true
                implicitHeight: wrong.implicitHeight + 28
                border.color: page.error && page.error.kind === "stopped" ? VirusLook.cardBorder : TravelLook.warnLine
                color: page.error && page.error.kind === "stopped" ? VirusLook.card : TravelLook.warnSoft
                Column {
                    id: wrong
                    x: 18; y: 14; width: parent.width - 36
                    spacing: 6
                    Line { width: parent.width; text: page.error ? page.error.words : ""; strong: true; size: 13.5 }
                    Line { width: parent.width; visible: text !== ""; text: page.error && page.error.names ? page.error.names.slice(0, 5).join("\n") : ""; size: 12; soft: true; wrapMode: Text.WrapAnywhere }
                    Line { width: parent.width; text: page.stage <= 2 ? qsTr("Nothing has left this computer.") : qsTr("Everything is whole on the drive."); size: 12.5; soft: true }
                }
            }
            PlainCard {
                Layout.fillWidth: true; Layout.fillHeight: true
                implicitHeight: steps.implicitHeight + 24
                Column {
                    id: steps
                    anchors.verticalCenter: parent.verticalCenter
                    x: 18; width: parent.width - 36
                    spacing: Math.max(10, Math.min(26, (parent.height - 4 * 44 - 16) / 4))
                    Repeater {
                        model: [
                            { title: qsTr("Copied and locked"), text: page.live.files ? (page.stage === 1 ? qsTr("%1 of %2 files").arg(page.count(page.live.filesDone)).arg(page.count(page.live.files)) : qsTr("%1 in %2 files").arg(Travel.sizeText(Travel.trip.bytes || page.live.total || 0)).arg(page.count(Travel.trip.files || page.live.files))) : qsTr("Sealed before it leaves") },
                            { title: qsTr("Read back and compared"), text: page.stage === 2 && page.live.files ? qsTr("%1 of %2 files. Every one, byte for byte").arg(page.count(page.live.filesDone)).arg(page.count(page.live.files)) : qsTr("Every one, byte for byte") },
                            { title: qsTr("Taken off this computer"), text: page.stage < 3 ? qsTr("Only when all of them match") : qsTr("Each file is written over first, then removed") },
                            { title: qsTr("The empty space written over"), text: page.ssd ? qsTr("And the SSD is told to forget it. It keeps a few spare blocks no program can reach, so a laboratory might still find scraps.")
                                                                                       : qsTr("What was deleted before goes too. The last few megabytes can’t be reached, so a laboratory might still find scraps.") }]
                        Row {
                            id: st
                            required property var modelData
                            required property int index
                            readonly property bool done: index + 1 < page.stage
                            readonly property bool now: index + 1 === page.stage
                            width: steps.width
                            spacing: 14
                            Rectangle {
                                width: 34; height: 34; radius: VirusLook.square ? 0 : 17
                                anchors.verticalCenter: parent.verticalCenter
                                color: st.done ? TravelLook.okFill : st.now ? (VirusLook.mono ? VirusLook.paper : TravelLook.home.soft) : "transparent"
                                border.width: st.done ? 0 : st.now ? 2 : 1
                                border.color: st.now ? TravelLook.homeInk : TravelLook.dashed
                                PathIcon { visible: st.done; anchors.centerIn: parent; size: 18; lineWidth: 2.8; path: VirusLook.icons.check; color: VirusLook.mono ? VirusLook.paper : "#FFFFFF" }
                                Line { visible: !st.done; anchors.centerIn: parent; text: Say.digits(String(st.index + 1)); size: 14; font.weight: Font.Bold; color: st.now ? TravelLook.homeInk : Theme.c.muted }
                            }
                            TwoLines { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 48; title: st.modelData.title; text: st.modelData.text; titleSize: 14; textSize: 12; opacity: st.done || st.now ? 1 : 0.8 }
                        }
                    }
                }
            }
            PlainCard {
                visible: page.error === null
                Layout.fillWidth: true
                implicitHeight: traces.implicitHeight + 30
                Column {
                    id: traces
                    x: 18; y: 14; width: parent.width - 36
                    spacing: 12
                    Row {
                        spacing: 10
                        Line { id: too; text: qsTr("Their traces go too"); strong: true; size: 14 }
                        Line { anchors.baseline: too.baseline; text: qsTr("and come back when you unpack"); size: 12; soft: true }
                    }
                    Grid {
                        width: parent.width
                        columns: 2; columnSpacing: 16; rowSpacing: 10
                        Repeater {
                            model: [[VirusLook.icons.clock, "#B45309", qsTr("Older versions")], [VirusLook.icons.search, "#2563EB", qsTr("What search knew")], [TravelLook.icons.small, "#7C3AED", qsTr("Small pictures")], [TravelLook.icons.file, "#475569", qsTr("Recent files")],
                                    [TravelLook.icons.trash, "#64748B", qsTr("The Trash")], [TravelLook.icons.clip, "#0891B2", qsTr("Copied things (pins come back)")], [VirusLook.icons.globe, "#EA580C", qsTr("Signed-in sites")], [TravelLook.icons.key, "#15803D", qsTr("Backup’s password")]].filter((x) => x[0] !== VirusLook.icons.globe || page.live.sites !== false)
                            Row {
                                required property var modelData
                                width: (traces.width - 16) / 2
                                spacing: 10
                                IconBox { id: tb; size: 28; path: parent.modelData[0]; hue: parent.modelData[1] }
                                Line { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 38; text: parent.modelData[2]; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                            }
                        }
                    }
                }
            }
        }
    }
}
