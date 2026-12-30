import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "AiPaint.js" as AiPaint
import "AiLog.js" as AiLog

// Security Center's part of the assistant (the canvas board AIRecords,
// "Security Center"): the engine drawn in its room with the five walls that
// hold it in plain words, and what was handed to it lately (kinds and sizes,
// never the words), with the way to the whole AI log.
Column {
    id: sec
    property var host
    signal openLog()
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ai: AiPaint.ai(t, c)
    readonly property var tone: AiPaint.tones(t, c)
    readonly property var s: Ai.status || ({})
    readonly property var inUse: (s.models || []).find((m) => m.inUse) || null
    property var latest: []

    function load() { if (Ai.present) Ai.loadLog(false) }
    readonly property bool present: Ai.present
    onPresentChanged: load()
    Component.onCompleted: load()
    Connections {
        target: Ai
        function onLogLoaded(entries, everyone) {
            if (everyone) return
            sec.latest = AiLog.rows(entries, sec.s.models, (n) => Ai.bytes(n)).filter((r) => r.kind !== "change").slice(0, 3)
        }
    }

    // ---- the engine in its room, and its walls -----------------------------------------
    PageHero {
        width: parent.width
        hue: AiPaint.AI
        padding: 16
        Column {
            width: parent.width
            spacing: 12
            Item {
                width: parent.width; height: 28
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    Item {
                        width: 26; height: 26
                        FxIcon { id: engineIcon; anchors.fill: parent; size: 26; iconId: "ai" }
                        IconTile { visible: !engineIcon.available; size: 26; path: AiPaint.icons.spark; fg: "#7E22CE"; bg: "#F3E8FF" }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("AI engine: kept apart by the system itself")
                        color: sec.c.text; font.family: sec.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading; Accessible.name: text
                    }
                }
                Rectangle {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: checkedRow.implicitWidth + 16; height: 22
                    radius: sec.c.square ? 0 : 6
                    color: sec.tone.ok.soft
                    border.width: sec.c.mono ? 1 : 0; border.color: sec.c.text
                    Row {
                        id: checkedRow
                        anchors.centerIn: parent
                        spacing: 5
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.6; path: AiPaint.icons.check; color: sec.tone.ok.ink }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: sec.s.wallsChecked > 0 ? qsTr("Checked %1: it couldn’t get out").arg(AiPaint.hhmm(sec.s.wallsChecked)) : qsTr("Checked each time it starts")
                            color: sec.tone.ok.ink; font.family: sec.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                        }
                    }
                }
            }
            Item {
                id: engineRow
                readonly property bool narrow: width < 680
                width: parent.width
                height: narrow ? engineWalls.height + 14 + kept.implicitHeight : Math.max(engineWalls.height, kept.implicitHeight)
                AiWalls {
                    id: engineWalls
                    width: engineRow.narrow ? parent.width : Math.min(490, parent.width * 0.64)
                    height: 200
                    inside: !Ai.on ? qsTr("Off") : sec.inUse ? sec.inUse.name : qsTr("No model yet")
                }
                Column {
                    id: kept
                    x: engineRow.narrow ? 0 : engineWalls.width + 20
                    y: engineRow.narrow ? engineWalls.height + 14 : (parent.height - implicitHeight) / 2
                    width: parent.width - x
                    spacing: 9
                    Repeater {
                        model: [[qsTr("No network at all"), qsTr("Its own network space, with no devices in it.")],
                                [qsTr("Can’t even try"), qsTr("The kernel refuses it every network connection.")],
                                [qsTr("Reads only its model"), qsTr("Nothing in anyone’s home folder.")],
                                [qsTr("No rights of its own"), qsTr("A throwaway user, made at each start.")],
                                [qsTr("Checked at every start"), qsTr("Zirah first tries to get out from inside.")]]
                        delegate: Row {
                            required property var modelData
                            width: kept.width
                            spacing: 9
                            PathIcon { y: 2; size: 13; lineWidth: 2.6; path: AiPaint.icons.check; color: sec.tone.ok.ink }
                            Column {
                                width: parent.width - 22
                                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData[0]; color: sec.c.text; font.family: sec.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData[1]; color: sec.c.muted; font.family: sec.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- what was handed to it lately ----------------------------------------------------
    Card {
        width: parent.width
        Item {
            width: parent.width; height: 42
            Row {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 14 - 14 - openLogText.width - 12
                spacing: 8
                Text { id: givenTitle; width: Math.min(implicitWidth, parent.width); elide: Text.ElideRight; text: qsTr("What the assistant was given lately"); color: sec.c.text; font.family: sec.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
                Text { anchors.baseline: givenTitle.baseline; width: Math.max(0, Math.min(implicitWidth, parent.width - givenTitle.width - 8)); elide: Text.ElideRight; text: qsTr("kinds and sizes, never the words"); color: sec.c.muted; font.family: sec.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            Text {
                id: openLogText
                anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Open the AI log…")
                color: sec.c.mono ? sec.c.text : sec.c.accent
                font.family: sec.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                font.underline: sec.c.mono || logMouse.containsMouse
                Accessible.role: Accessible.Link; Accessible.name: text
                Accessible.onPressAction: sec.openLog()
                MouseArea { id: logMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sec.openLog() }
            }
        }
        Item {
            visible: sec.latest.length === 0
            width: parent.width; height: 52
            Rectangle { width: parent.width; height: 1; color: sec.c.divider }
            Text {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 28; wrapMode: Text.Wrap
                text: Ai.present ? qsTr("Nothing yet. When someone asks it something, the kind of thing and its size show here, never the words.")
                                 : qsTr("The AI service isn’t answering, so its log can’t be read just now.")
                color: sec.c.muted; font.family: sec.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Repeater {
            model: sec.latest
            delegate: Item {
                id: lrow
                required property var modelData
                width: parent.width; height: 36
                readonly property var kh: AiPaint.hue(AiPaint.kindHue[modelData.kind] || AiPaint.kindHue.change, sec.t, sec.c)
                Rectangle { width: parent.width; height: 1; color: sec.c.divider }
                Text { x: 14; width: 44; anchors.verticalCenter: parent.verticalCenter; text: AiLog.when(lrow.modelData.t); color: sec.c.text; font.family: sec.t.font; font.pixelSize: Theme.fs(12.5) }
                Item {
                    id: whereIcon
                    x: 62; anchors.verticalCenter: parent.verticalCenter
                    width: 20; height: 20
                    FxIcon { id: wpic; anchors.fill: parent; size: 20; iconId: lrow.modelData.icon }
                    Rectangle {
                        visible: !wpic.available
                        anchors.fill: parent; radius: sec.c.square ? 0 : 5
                        color: sec.c.mono ? sec.c.bg : sec.tone.none.soft
                        border.width: sec.c.mono ? 1 : 0; border.color: sec.c.text
                        Text { anchors.centerIn: parent; text: (lrow.modelData.where || "?").charAt(0).toUpperCase(); color: sec.c.text; font.family: sec.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                    }
                }
                Text { x: 92; width: 100; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: lrow.modelData.where; color: sec.c.text; font.family: sec.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Rectangle {
                    id: kindPill
                    x: 196; anchors.verticalCenter: parent.verticalCenter
                    width: kindText.implicitWidth + 16; height: 20
                    radius: sec.c.square ? 0 : 10
                    color: sec.c.mono ? sec.c.bg : lrow.kh.soft
                    border.width: sec.c.mono ? 1 : 0; border.color: sec.c.text
                    Text { id: kindText; anchors.centerIn: parent; text: AiLog.kindLabel(lrow.modelData.kind); color: lrow.kh.ink; font.family: sec.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                }
                Text {
                    anchors.left: kindPill.right; anchors.leftMargin: 12
                    anchors.right: whoText.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    text: lrow.modelData.what
                    color: sec.c.text; font.family: sec.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text { id: whoText; anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; text: lrow.modelData.who; color: sec.c.text; font.family: sec.t.font; font.pixelSize: Theme.fs(12.5) }
            }
        }
    }
}
