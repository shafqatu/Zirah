import QtQuick
import Zirah.Ui
import Zirah.Welcome
import "AiPaint.js" as AiPaint

// Step 8, the AI assistant, as the board AISetup ("Welcome") has it: the
// assistant drawn in its room (what you can hand it, what it can never
// reach), the switch (off unless turned on), the model Zirah picked for this
// computer with the others that fit a click away, three promises, and things
// people ask it. Turned on, it's switched on at Done and its model downloads
// after setup (zirah-welcome-helper: the AI service, as root).
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var h: host || ({})
    readonly property var ai: AiPaint.ai(Theme.t, Theme.c)
    readonly property var s: Ai.status || ({})
    readonly property var models: s.models || []
    readonly property var picked: models.find((m) => m.id === page.h.aiModel) || null
    readonly property bool can: Ai.present && models.length > 0
    property bool choosing: false
    // The model Zirah picked for this computer, until another is chosen
    function fill() {
        if (!host) return
        if (host.aiModel === "" && s.recommended) host.aiModel = s.recommended
        const m = models.find((x) => x.id === host.aiModel)
        host.aiModelName = m ? m.name : ""
    }
    onHostChanged: fill()
    Connections { target: Ai; function onChanged() { page.fill() } }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        StepHeader {
            id: header
            width: parent.width
            eyebrow: page.host ? page.host.stepText("ai") : ""
            title: qsTr("The professor’s AI, on this computer")
            sub: qsTr("Optional, and off unless you turn it on. You can change this any time in Control Panel.")
        }

        // The room it lives in
        Hero {
            id: hero
            y: header.height + 12
            width: parent.width
            height: 188
            hue: AiPaint.AI
            AiWalls {
                id: walls
                x: 14; y: 10
                width: Math.min(486, parent.width - 270); height: 168
                tagW: 158
                inside: page.h.aiOn ? (page.picked ? page.picked.name : qsTr("On")) : qsTr("Off for now")
            }
            Column {
                x: walls.x + walls.width + 22
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 18
                spacing: 8
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("It lives in a room with no way out")
                    color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
                    text: qsTr("It answers questions, explains things and drafts text. Ask it to do something, like a timer or the night light, and it does it with an Undo. It can’t go online or open your files by itself.")
                    color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        // The switch, and the model picked for this computer
        Tile {
            id: switchCard
            y: hero.y + hero.height + 8
            width: parent.width
            height: 70
            big: true
            Toggle {
                id: toggle
                x: 16; anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Turn on the professor’s AI")
                enabled: page.can
                checked: page.h.aiOn === true
                onToggled: (on) => page.host.aiOn = on
            }
            Column {
                x: 70; anchors.verticalCenter: parent.verticalCenter
                width: modelCard.x - x - 16
                spacing: 2
                Text { text: qsTr("Turn on the professor’s AI"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: !page.can ? qsTr("The AI service isn’t answering, so this waits: turn it on later in Control Panel › Professor.")
                        : page.h.aiOn ? qsTr("On. The model downloads after setup, on a network that isn’t metered.")
                        : qsTr("Off for now. If you turn it on, the model downloads after setup, on a network that isn’t metered.")
                    color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            // The model Zirah picked: Change… shows the others that fit
            Rectangle {
                id: modelCard
                visible: !!page.picked
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(300, parent.width * 0.4); height: 46
                radius: Look.k.ir
                color: page.ai.soft
                border.width: 1; border.color: page.ai.line
                PathIcon { id: sparkle; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; path: AiPaint.icons.spark; color: page.ai.ink }
                Column {
                    anchors.left: sparkle.right; anchors.leftMargin: 10
                    anchors.right: parent.right; anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: page.picked ? qsTr("%1 · %2").arg(page.picked.name).arg(Ai.bytes(page.picked.bytes)) : ""
                        color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        textFormat: Text.StyledText
                        readonly property string why: page.picked && page.picked.recommended ? qsTr("Picked for %1 of memory").arg(AiPaint.gb(page.s.hardware ? page.s.hardware.memGB : 0)) : qsTr("Your choice")
                        text: why + " · <u>" + qsTr("Change…") + "</u>"
                        color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.choosing = !page.choosing }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Model: %1. Change").arg(page.picked ? page.picked.name : "")
                Accessible.onPressAction: page.choosing = !page.choosing
            }
        }

        // Three promises
        Row {
            id: promises
            y: switchCard.y + switchCard.height + 8
            width: parent.width
            spacing: 10
            Repeater {
                model: [[AiPaint.icons.lock, qsTr("Only on this computer"), qsTr("The AI has no way to the internet. The system cuts it off; it isn’t a setting.")],
                        [AiPaint.icons.hand, qsTr("Sees what you give it"), qsTr("What you type, select or drop on it. Never your files or your screen by itself.")],
                        [AiPaint.icons.click, qsTr("An Undo for each thing"), qsTr("Only what you ask, from Zirah’s own list. Never passwords or protections.")]]
                delegate: Tile {
                    id: promise
                    required property var modelData
                    width: (promises.width - 20) / 3; height: 78
                    IconBox {
                        x: 14; y: 12
                        width: 32; height: 32; iconSize: 17
                        color: page.ai.soft
                        ink: page.ai.ink
                        path: promise.modelData[0]
                    }
                    Column {
                        x: 56; y: 10
                        width: parent.width - x - 12
                        spacing: 2
                        Text { width: parent.width; elide: Text.ElideRight; text: promise.modelData[1]; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; lineHeight: 1.05; text: promise.modelData[2]; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }

        // Things people ask it
        Tile {
            y: promises.y + promises.height + 8
            width: parent.width
            height: asks.implicitHeight + 26
            big: true
            AiAsks { id: asks; x: 16; y: 13; width: parent.width - 32 }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: AiPaint.icons.lock
        text: qsTr("No cloud models: nothing you ask leaves this computer.")
        Btn { text: qsTr("Back"); onClicked: page.host.back() }
        Btn { text: qsTr("Continue"); kind: "primary"; pad: 26; onClicked: page.host.next() }
    }

    // The models that fit, to pick another
    MouseArea { anchors.fill: parent; visible: page.choosing; onClicked: page.choosing = false }
    Rectangle {
        visible: page.choosing
        z: 10
        anchors.right: parent.right; anchors.rightMargin: 16
        y: switchCard.y + modelCard.y + modelCard.height + 6
        width: 330; height: chooseCol.implicitHeight + 16
        radius: Look.k.r
        color: Theme.t.popSolid
        border.width: 1; border.color: Look.mono ? Look.ink : Theme.t.popBorder
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Models that fit this computer")
        Column {
            id: chooseCol
            x: 8; y: 8; width: parent.width - 16
            spacing: 2
            Text { leftPadding: 6; bottomPadding: 4; text: qsTr("Models that fit this computer"); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
            Repeater {
                model: page.models.filter((m) => m.fits)
                delegate: Rectangle {
                    id: opt
                    required property var modelData
                    readonly property bool on: page.h.aiModel === modelData.id
                    width: chooseCol.width; height: 42
                    radius: Look.k.rowR
                    color: on ? page.ai.soft : (optMouse.containsMouse ? Theme.t.hover : "transparent")
                    Radio { x: 8; anchors.verticalCenter: parent.verticalCenter; on: opt.on; fill: page.ai.mid }
                    Column {
                        x: 36; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 8
                        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("%1 · %2").arg(opt.modelData.name).arg(Ai.bytes(opt.modelData.bytes)) + (opt.modelData.recommended ? " · " + qsTr("best here") : ""); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: opt.modelData.what; color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    MouseArea { id: optMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { page.host.aiModel = opt.modelData.id; page.host.aiModelName = opt.modelData.name; page.choosing = false } }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: opt.modelData.name
                    Accessible.checked: opt.on
                }
            }
        }
    }
}
