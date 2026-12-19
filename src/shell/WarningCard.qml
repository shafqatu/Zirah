import QtQuick
import Ferrix.Ui
import Ferrix.Shell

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
        height: visible ? row.implicitHeight + 25 : 0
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
