import QtQuick
import QtQuick.Window
import Ferrix.Ui

// One question and its answer, as the board's Ask window shows them: what
// was handed (chips), the question in a bubble on the right, the answer
// beside the professor's face, each thing he did with a tick and Undo
// (16 Dec 2026), the Help page it came from, the buttons, and a line saying
// who answered, how fast and whether it's kept.
Column {
    id: turn
    property string question: ""
    property var handed: []
    property string answer: ""
    // "" (answered or answering), "waking", "thinking", "failed"
    property string status: ""
    property string why: ""
    property var suggestions: []
    property string meta: ""
    property bool stopped: false
    property bool live: false
    // Done for the person: [{a, said, sub, state: pend|done|failed|undoing|undone, why, undo}]
    property var did: []
    // The page of Ferrix Help it came from (id, its question)
    property string help: ""
    property string src: ""
    // Failed, the last one, and nothing done for it: "Try again" asks it once more
    property bool canRetry: false
    signal retryPressed()
    // Beside the footnote: what would keep an answer that wasn't kept
    property string metaAction: ""
    signal metaActionPressed()
    // The professor's pictures (PictureBox.qml): the answer offers Paint it;
    // the picture's state, and what the person pressed
    property bool paint: false
    property var pic: null
    signal picturePressed(string what)
    signal pickedSuggestion(int index)
    signal undoPressed(int index)
    signal redoPressed(int index)
    spacing: 12

    // What it was handed with this question
    Flow {
        visible: turn.handed.length > 0
        width: parent.width
        spacing: 6
        Text {
            height: 24; verticalAlignment: Text.AlignVCenter
            text: qsTr("Handed to it:")
            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Repeater {
            model: turn.handed
            delegate: HandedChip { required property var modelData; item: modelData; removable: false }
        }
    }

    // The question
    Item {
        visible: turn.question !== ""
        width: parent.width
        height: bubble.height
        Rectangle {
            id: bubble
            anchors.right: parent.right
            width: Math.min(Math.max(120, parent.width * 0.78), qText.implicitWidth + 26)
            height: qText.height + 18
            radius: Look.square ? 0 : 14
            bottomRightRadius: Look.square ? 0 : 4
            color: Look.qBg
            border.width: Look.mono ? 1 : 0
            border.color: Look.ink
            Text {
                id: qText
                x: 13; y: 9
                width: parent.width - 26
                text: turn.question
                wrapMode: Text.Wrap
                color: Look.qInk
                lineHeight: 1.12
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
        }
    }

    // The answer, beside the sparkle
    Row {
        width: parent.width
        spacing: 10
        Item {
            width: 32; height: 32
            Image {
                id: face
                anchors.fill: parent
                source: "file:///usr/share/ferrix/professor/face-" + (Look.mono ? "pen" : "ink") + ".webp"
                sourceSize: Qt.size(32 * Screen.devicePixelRatio, 32 * Screen.devicePixelRatio)
                smooth: true; mipmap: true
                // A slow pulse while it wakes or thinks (none with Reduce motion).
                // Only while shown: the live turn stays in the page, hidden, with
                // nothing asked, and a running animation redraws the window 60
                // times a second even out of sight
                SequentialAnimation on opacity {
                    running: turn.visible && (turn.status === "waking" || turn.status === "thinking") && !Theme.reduceMotion
                    loops: Animation.Infinite
                    alwaysRunToEnd: true
                    NumberAnimation { from: 1; to: 0.35; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 0.35; to: 1; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                }
            }
        }
        Column {
            width: parent.width - 42
            spacing: 6
            anchors.verticalCenter: turn.status === "waking" || turn.status === "thinking" ? parent.verticalCenter : undefined
            // Waiting for the first words
            Text {
                visible: turn.status === "waking" || turn.status === "thinking"
                width: parent.width
                text: turn.status === "waking" ? qsTr("Waking up…") : qsTr("Thinking…")
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
            }
            Text {
                visible: turn.status === "waking"
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("The model is loading into memory, so the first answer takes a few seconds.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
            AnswerText {
                visible: turn.answer !== ""
                width: parent.width
                text: turn.answer
            }
            // It couldn't answer: why, in plain words
            Rectangle {
                visible: turn.status === "failed"
                width: parent.width
                height: failRow.implicitHeight + 16
                radius: Look.ir
                color: Look.tone("bad").soft
                border.width: 1
                border.color: Look.tone("bad").line
                Row {
                    id: failRow
                    x: 10; y: 8
                    width: parent.width - 20
                    spacing: 8
                    PathIcon { size: 14; lineWidth: 2.2; color: Look.tone("bad").ink; path: Look.icons.warn }
                    Text {
                        width: parent.width - 22 - (retryLink.visible ? retryLink.implicitWidth + 16 : 0)
                        text: turn.why
                        wrapMode: Text.Wrap
                        color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Text {
                    id: retryLink
                    anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    visible: turn.canRetry
                    text: qsTr("Try again")
                    color: Look.mono ? Look.ink : Theme.t.accent
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    font.underline: retryMouse.containsMouse || Look.mono
                    Accessible.role: Accessible.Button
                    Accessible.name: text
                    MouseArea {
                        id: retryMouse
                        anchors.fill: parent; anchors.margins: -6
                        hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: turn.retryPressed()
                    }
                }
            }
        }
    }

    // Each thing done: a tick, how it is now, Undo
    Repeater {
        model: turn.did
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            readonly property var d: modelData
            readonly property bool good: d.state === "done"
            x: 42
            width: turn.width - 42
            height: Math.max(46, rowText.implicitHeight + 16)
            radius: Look.ir
            color: good && !Look.mono ? Look.tone("ok").soft : "transparent"
            border.width: 1
            border.color: d.state === "failed" ? Look.tone("bad").line : good ? Look.tone("ok").line : Look.line
            opacity: d.state === "undone" ? 0.75 : 1
            Rectangle {
                x: 10; anchors.verticalCenter: parent.verticalCenter
                width: 22; height: 22; radius: Look.square ? 0 : 11
                color: row.good ? Look.tone("ok").ink : row.d.state === "failed" ? Look.tone("bad").ink : row.d.state === "undone" ? Look.muted : "transparent"
                border.width: row.d.state === "pend" || row.d.state === "undoing" ? 2 : 0
                border.color: Look.muted
                PathIcon {
                    anchors.centerIn: parent; size: 14; lineWidth: 3
                    visible: row.d.state !== "pend" && row.d.state !== "undoing"
                    color: Look.mono && row.good ? Look.paper : "#FFFFFF"
                    path: row.good ? "M5 12.5l4.5 4.5L19 7.5" : row.d.state === "failed" ? "M7 7l10 10 M17 7L7 17" : "M7 12h10"
                }
            }
            Column {
                id: rowText
                x: 42; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - undoLink.width - 24
                spacing: 1
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: row.d.said
                    font.strikeout: row.d.state === "undone"
                    color: row.d.state === "undone" ? Look.muted : Look.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    visible: text !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: row.d.state === "failed" ? (row.d.why || "") : row.d.state === "undone" ? qsTr("Undone, as it was before") : (row.d.sub || "")
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Text {
                id: undoLink
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                visible: (row.good && !!row.d.undo) || row.d.state === "undone"
                text: row.good ? qsTr("Undo") : qsTr("Redo")
                color: Look.mono ? Look.ink : Theme.t.accent
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                font.underline: undoMouse.containsMouse || Look.mono
                Accessible.role: Accessible.Button
                Accessible.name: text
                MouseArea {
                    id: undoMouse
                    anchors.fill: parent; anchors.margins: -6
                    hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: row.good ? turn.undoPressed(row.index) : turn.redoPressed(row.index)
                }
            }
        }
    }

    // Paint it, the picture as it's painted, and the picture
    PictureBox {
        visible: !turn.live && (turn.paint || turn.pic !== null)
        x: 42
        width: parent.width - 42
        paint: turn.paint
        pic: turn.pic
        onPaintPressed: turn.picturePressed("paint")
        onGetPressed: turn.picturePressed("get")
        onNotNowPressed: turn.picturePressed("notNow")
        onStopPressed: turn.picturePressed("stop")
        onSavePressed: turn.picturePressed("save")
        onPaintAppPressed: turn.picturePressed("paintApp")
        onCopyPressed: turn.picturePressed("copy")
        onShowSavedPressed: turn.picturePressed("showSaved")
    }

    // From Help › …: the page it came from; a click opens it in Ferrix Help
    Row {
        visible: turn.src !== "" && !turn.live && !turn.did.some(d => d.state === "done" || d.state === "pend" || d.state === "undoing")
        x: 42
        spacing: 8
        Rectangle {
            height: 26
            width: srcRow.implicitWidth + 20
            radius: Look.square ? 0 : 13
            color: srcMouse.containsMouse ? Look.qBg : "transparent"
            border.width: 1; border.color: Look.line
            Row {
                id: srcRow
                x: 10; anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; color: Look.muted; path: "M5 4h9a4 4 0 0 1 4 4v12H9a4 4 0 0 1-4-4zM5 16a4 4 0 0 1 4-4h9" }
                Text { text: qsTr("From Help › %1").arg(turn.src); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            MouseArea { id: srcMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Ask.openHelp(turn.help) }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Show me")
            color: Look.mono ? Look.ink : Theme.t.accent
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            font.underline: showMouse.containsMouse || Look.mono
            MouseArea { id: showMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Ask.showMe(turn.help) }
        }
    }

    Suggestions {
        visible: turn.suggestions.length > 0
        x: 42
        width: parent.width - 42
        items: turn.suggestions
        onPicked: (i) => turn.pickedSuggestion(i)
    }

    Row {
        visible: turn.meta !== ""
        x: 42
        width: parent.width - 42
        spacing: 6
        PathIcon { y: 1; size: 12; lineWidth: 2.2; color: Look.muted; path: turn.stopped ? Look.icons.stop : Look.icons.lock }
        Text {
            width: parent.width - 18 - (keepLink.visible ? keepLink.implicitWidth + 10 : 0)
            text: turn.meta
            wrapMode: Text.Wrap
            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
        Text {
            id: keepLink
            visible: turn.metaAction !== ""
            text: turn.metaAction
            color: Look.mono ? Look.ink : Theme.t.accent
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
            font.underline: keepMouse.containsMouse || Look.mono
            Accessible.role: Accessible.Button
            Accessible.name: text
            MouseArea {
                id: keepMouse
                anchors.fill: parent; anchors.margins: -6
                hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: turn.metaActionPressed()
            }
        }
    }
}
