import QtQuick
import Zirah.Ui
import Zirah.Shell

// One of the helper's warnings (Warnings, warnings.h), top right under the
// security questions (SecurityPrompts.qml): the professor acting it out, what
// happened, what it means for your work, and what to do about it. With the
// professor switched off (Control Panel › Notifications) the app's icon or a
// small drawing takes his place and the card is narrower in the left column.
//
// Like the questions it never takes the keyboard: typing in a window can't
// press Close or Turn off. The clock's panel lists the same warnings with the
// same buttons, and that can be reached with the keyboard.
Rectangle {
    id: card
    property var warning: ({})
    readonly property var t: Theme.t
    readonly property bool square: t.popRadius === 0
    readonly property bool mono: t.style === "mono"
    readonly property bool him: Shell.prefs["professor.show"] !== false
    // Through text, so that a title that changes every second (the countdown)
    // doesn't make the buttons again under the finger pressing one
    readonly property string buttonsText: JSON.stringify(warning.buttons || [])
    readonly property var buttons: JSON.parse(buttonsText)
    readonly property string gaugeText: JSON.stringify(warning.gauge || [])
    readonly property var gauge: JSON.parse(gaugeText)
    readonly property string legendText: JSON.stringify(warning.legend || [])
    readonly property var legend: JSON.parse(legendText)
    // A crash's report (src/problems): {mode: ask, own, itself} or {mode: sent, line}
    readonly property string reportText: JSON.stringify(warning.report || {})
    readonly property var report: JSON.parse(reportText)
    readonly property color reportInk: mono ? t.text : t.dark ? "#4ADE80" : "#15803D"

    width: 460
    height: top.height + foot.height + 2
    radius: t.popRadius
    color: t.popSolid
    border.width: 1
    border.color: t.popBorder
    Accessible.role: Accessible.AlertMessage
    Accessible.name: (warning.title || "") + " " + (warning.body || "")

    // Drops in from the bar
    readonly property string shownId: visible ? warning.id || "" : ""
    onShownIdChanged: if (shownId !== "" && !Theme.reduceMotion) dropIn.restart()
    transform: Translate { id: drop }
    ParallelAnimation {
        id: dropIn
        NumberAnimation { target: drop; property: "y"; from: -16; to: 0; duration: Theme.durSlow; easing.type: Easing.OutBack; easing.overshoot: 0.8 }
        NumberAnimation { target: card; property: "opacity"; from: 0; to: 1; duration: Theme.dur }
    }

    // A colour of the bars: filled, or lines in black and white
    function tone(name) {
        return name === "1" ? t.accent : name === "2" ? t.warnDot : name === "3" ? t.danger
             : name === "low" ? t.danger : name === "good" ? t.okDot : Qt.alpha(t.text, t.dark ? 0.34 : 0.38)
    }
    function fill(x, name, left, wide, high) {
        if (!mono) { x.fillStyle = tone(name); x.fillRect(left, 0, wide, high); return }
        x.fillStyle = x.strokeStyle = t.text
        if (name === "1" || name === "low" || name === "good") { x.fillRect(left, 0, wide, high); return }
        x.save()
        x.beginPath(); x.rect(left, 0, wide, high); x.clip()
        if (name === "rest") {
            x.lineWidth = 1
            x.strokeRect(left + 0.5, -1, wide - 1, high + 2)
        } else {
            // Two and three: thick and thin lines
            x.lineWidth = name === "2" ? 2.4 : 1
            x.beginPath()
            for (let i = left - high; i < left + wide + high; i += name === "2" ? 5 : 4) { x.moveTo(i, high); x.lineTo(i + high, 0) }
            x.stroke()
        }
        x.restore()
    }
    component Paper: Canvas {
        property string look: ""
        readonly property var key: [look, card.gaugeText, card.mono, card.t.text, card.t.popSolid, width, height]
        onKeyChanged: requestPaint()
    }

    Item {
        id: top
        x: 1; y: 1
        width: parent.width - 2
        height: Math.max(card.him ? 174 : 62, words.implicitHeight + 32)
        // Him, standing on the line above the buttons
        Item {
            id: stage
            visible: card.him
            width: 168
            height: parent.height
            Professor {
                x: -2
                anchors.bottom: parent.bottom
                anchors.bottomMargin: -1
                width: 176; height: 176
                move: card.warning.move || "calm"
                loop: card.warning.loop === true
                description: qsTr("The professor. Press to see his move again.")
            }
        }
        Item {
            visible: !card.him
            x: 15; y: 17
            width: 34; height: 34
            readonly property string glyph: card.warning.glyph || ""
            AppTile {
                anchors.fill: parent
                visible: parent.glyph === ""
                size: 34
                appId: card.warning.appId || ""
                icon: card.warning.icon || "application-x-executable"
            }
            PathIcon {
                anchors.centerIn: parent
                visible: parent.glyph !== ""
                size: 28
                color: card.warning.urgent ? card.t.danger : card.t.text
                path: parent.glyph === "battery" ? "M3 8h15v8H3z M21 11v2 M6 11v2"
                    : parent.glyph === "lock" ? "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 6.6-1.6 M12 14.5v2"
                                                 : "M4 5h16v14H4z M4 14h16 M16.5 16.6h.01 M8 8.5h8"
            }
        }
        Column {
            id: words
            x: card.him ? 176 : 62
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 34
            spacing: 5
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: card.warning.title || ""
                color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
            }
            Text {
                visible: text !== ""
                width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
                text: card.warning.body || ""
                color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(14.5)
            }
            Item { visible: card.gauge.length > 0; width: 1; height: 1 }
            // How full: the battery, or what's on the disk
            Paper {
                visible: card.gauge.length > 0
                width: parent.width; height: 14
                onPaint: {
                    const x = getContext("2d"), r = Math.min(7, card.t.pRadius), w = width, h = height
                    x.reset()
                    x.beginPath(); x.roundedRect(0, 0, w, h, r, r)
                    x.fillStyle = card.mono ? card.t.popSolid : Qt.alpha(card.t.text, 0.09)
                    x.fill()
                    x.save(); x.clip()
                    const gap = card.gauge.length > 1 ? 2 : 0, room = w - gap * (card.gauge.length - 1)
                    let left = 0
                    for (const g of card.gauge) { const wide = Math.max(3, room * g.part); card.fill(x, g.tone, left, wide, h); left += wide + gap }
                    x.restore()
                    x.beginPath(); x.roundedRect(0.5, 0.5, w - 1, h - 1, Math.max(0, r - 0.5), Math.max(0, r - 0.5))
                    x.lineWidth = 1
                    x.strokeStyle = card.mono ? card.t.text : card.t.divider
                    x.stroke()
                }
            }
            Flow {
                visible: card.legend.length > 0
                width: parent.width
                topPadding: 3
                spacing: 4
                Repeater {
                    model: card.legend
                    delegate: Row {
                        required property var modelData
                        spacing: 5
                        rightPadding: 9
                        Paper {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 10; height: 10
                            look: modelData.tone
                            onPaint: {
                                const x = getContext("2d")
                                x.reset()
                                card.fill(x, modelData.tone, 0, width, height)
                                if (card.mono) { x.lineWidth = 1; x.strokeStyle = card.t.text; x.strokeRect(0.5, 0.5, width - 1, height - 1) }
                            }
                        }
                        Text { text: modelData.label; color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(13) }
                    }
                }
            }
        }
    }

    // What to do about it
    Rectangle {
        id: foot
        visible: card.buttons.length > 0
        x: 1
        anchors.top: top.bottom
        width: parent.width - 2
        height: visible ? row.implicitHeight + 25 + (strip.visible ? strip.height + 10 : 0) : 0
        color: card.mono ? card.t.popSolid : Qt.alpha(card.t.text, 0.04)
        bottomLeftRadius: Math.max(0, card.radius - 1)
        bottomRightRadius: Math.max(0, card.radius - 1)
        Rectangle { width: parent.width; height: 1; color: card.mono ? card.t.text : card.t.divider }
        Flow {
            id: row
            x: 13; y: 12
            width: parent.width - 26
            spacing: 8
            Repeater {
                model: card.buttons
                delegate: PushButton {
                    required property var modelData
                    required property int index
                    primary: index === 0
                    enabled: card.warning.busy !== true
                    fontSize: 14
                    padding: 16
                    height: 38
                    text: modelData.label
                    onClicked: Warnings.press(card.warning.id, modelData.key)
                }
            }
        }
        // The report: asked for (where it goes, the box for "by themselves", look and send or not),
        // or going by itself: waiting to go (it goes when it can), then sent once the receiver has it
        Rectangle {
            id: strip
            readonly property bool line: card.report.mode === "sent" || card.report.mode === "waiting"
            visible: card.report.mode === "ask" || line
            x: 13; y: row.y + row.implicitHeight + 12
            width: parent.width - 26
            height: visible ? (line ? sentLine.implicitHeight + 24 : ask.implicitHeight + 24) : 0
            radius: card.square ? 0 : 8
            color: card.mono ? card.t.popSolid
                 : card.report.mode === "sent" ? (card.t.dark ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.12) : "#ECFDF3")
                 : Qt.alpha(card.t.accent, card.t.dark ? 0.10 : 0.05)
            border.width: card.report.mode === "sent" && !card.mono ? 0 : 1
            border.color: card.mono ? card.t.text : Qt.alpha(card.t.accent, 0.35)
            // By itself: one quiet line, a clock while it waits, a tick once it's sent
            Row {
                visible: strip.line
                x: 12; y: 12
                width: parent.width - 24
                spacing: 10
                PathIcon {
                    anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.4
                    path: card.report.mode === "sent" ? "M5 12l5 5l9-10" : "M12 3a9 9 0 1 0 0.01 0z M12 7.5v4.8l3 1.8"
                    color: card.report.mode === "sent" ? card.reportInk : card.mono ? card.t.text : card.t.accent
                }
                Text {
                    id: sentLine
                    width: parent.width - 25
                    wrapMode: Text.Wrap
                    text: card.report.line || ""
                    color: card.report.mode === "sent" ? card.reportInk : card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(13.5)
                }
            }
            // Asked
            Column {
                id: ask
                visible: card.report.mode === "ask"
                x: 12; y: 12
                width: parent.width - 24
                spacing: 10
                Row {
                    width: parent.width
                    spacing: 10
                    Rectangle {
                        width: 30; height: 30; radius: card.square ? 0 : 6
                        color: card.mono ? card.t.popSolid : Qt.alpha(card.t.accent, 0.12)
                        border.width: card.mono ? 1 : 0; border.color: card.t.text
                        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; color: card.mono ? card.t.text : card.t.accent; path: "M6 3h8l4 4v14H6z M14 3v4h4 M9 11h6 M9 14.5h6 M9 18h4" }
                    }
                    Column {
                        width: parent.width - 40
                        spacing: 2
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Send a report so it can be fixed?"); color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            textFormat: Text.StyledText
                            linkColor: card.mono ? card.t.text : card.t.accent
                            text: qsTr("Goes only to Zirah’s report server and is deleted after 90 days.") + " <a href=\"privacy\"><b>" + qsTr("Privacy") + "</b></a>"
                            color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(13)
                            onLinkActivated: Warnings.press(card.warning.id, "report-privacy")
                            HoverHandler { cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                        }
                    }
                }
                // The box: only Zirah's own programs may send by themselves
                Row {
                    visible: card.report.own === true
                    spacing: 9
                    Rectangle {
                        id: box
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18; height: 18; radius: card.square ? 0 : 4
                        color: card.report.itself && !card.mono ? card.t.accent : card.t.popSolid
                        border.width: card.report.itself && !card.mono ? 0 : 1.5
                        border.color: card.mono ? card.t.text : Qt.alpha(card.t.text, 0.45)
                        PathIcon { anchors.centerIn: parent; visible: card.report.itself === true; size: 12; lineWidth: 2.6; path: "M5 12l5 5l9-10"; color: card.mono ? card.t.text : "#FFFFFF" }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Send these by themselves from now on"); color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(13.5) }
                    TapHandler { onTapped: Warnings.press(card.warning.id, "report-itself") }
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: qsTr("Send these by themselves from now on")
                    Accessible.checked: card.report.itself === true
                    Accessible.onToggleAction: Warnings.press(card.warning.id, "report-itself")
                    Accessible.onPressAction: Warnings.press(card.warning.id, "report-itself")
                }
                Flow {
                    width: parent.width
                    // (from the far end: mirrored in right-to-left languages)
                    layoutDirection: Qt.RightToLeft
                    spacing: 8
                    // Nothing goes from the card (the user, 26 Dec 2026: "Show report first"): its yes
                    // opens the report, cleaned, in its window, and it goes with that window's Send
                    PushButton { text: qsTr("Look and send…"); primary: true; fontSize: 14; padding: 14; height: 36; onClicked: Warnings.press(card.warning.id, "report-look") }
                    PushButton { text: qsTr("Don’t send"); fontSize: 14; padding: 14; height: 36; onClicked: Warnings.press(card.warning.id, "report-no") }
                }
            }
        }
    }

    // ×: not now (the countdown has no ×: plugging in is what stops it)
    Rectangle {
        visible: card.warning.step !== "countdown" && card.warning.busy !== true
        anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 6
        width: 28; height: 28; radius: card.square ? 0 : 6
        color: closeMouse.containsMouse ? card.t.hover : "transparent"
        PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.2; color: card.t.muted; path: "M5 5l14 14 M19 5L5 19" }
        MouseArea {
            id: closeMouse
            anchors.fill: parent
            hoverEnabled: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Close")
            onClicked: Warnings.dismiss(card.warning.id)
        }
    }
}
