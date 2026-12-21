import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// The friend's screen, as large as the window allows, with what was pointed
// out on it, and the tools under it. The keys are the friend's computer's
// while their screen has the keyboard, so nothing here has a shortcut.
FocusScope {
    id: page
    readonly property string who: Give.name || qsTr("Your friend")
    readonly property bool points: Give.may === "point"
    readonly property bool uses: Give.may === "use"
    readonly property var marks: Give.marks         // read once for all of them
    readonly property var file: Give.sending
    readonly property string fileState: file.state ?? ""
    readonly property bool busy: fileState === "asking" || fileState === "going"

    Rectangle {
        id: wall
        // Inside the panel's round corners
        readonly property int inset: Theme.t.panelRadius > 0 ? Math.ceil(Theme.t.panelRadius * 0.3) : 0
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: bar.top; leftMargin: inset; rightMargin: inset; topMargin: inset }
        color: FriendLook.mono ? FriendLook.paper : FriendLook.dk ? Qt.rgba(0, 0, 0, 0.35) : FriendLook.n(0.10)
        topLeftRadius: Math.max(0, Theme.t.panelRadius - inset); topRightRadius: topLeftRadius

        // Never turned round for a language read from the right: it's a screen
        Item {
            id: straight
            property bool upright: true
            anchors.fill: parent
            clip: true
            FriendPicture {
                id: view
                anchors.fill: parent
                focus: true
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("%1’s screen").arg(page.who)
                onNoteWanted: (x, y) => editor.start(x, y)
                HoverHandler { cursorShape: !page.points || Give.paused ? Qt.ArrowCursor : Give.tool === "draw" ? Qt.CrossCursor : Give.tool === "note" ? Qt.IBeamCursor : Qt.PointingHandCursor }
            }
            Item {
                id: over
                visible: view.here && !Give.paused
                x: view.picture.x; y: view.picture.y; width: view.picture.width; height: view.picture.height
                // 1 on a screen of 1440 points, smaller as it's drawn here
                readonly property real size: Math.max(0.72, Math.min(1.1, width / 1440))

                Repeater {
                    model: page.marks.length
                    delegate: Item {
                        id: mark
                        required property int index
                        readonly property var m: page.marks[index] ?? ({ kind: "" })
                        ArtBox {
                            id: ring
                            visible: mark.m.kind === "ring"
                            width: over.width * 0.171; height: width * 72 / 240
                            x: over.width * (mark.m.x ?? 0) - width / 2; y: over.height * (mark.m.y ?? 0) - height / 2
                            vw: 240; vh: 72
                            readonly property string scribble: "M30 14C90 2 200 2 226 26c18 22-50 40-116 40C50 66 4 56 8 34 12 18 60 8 132 9"
                            ArtPath { visible: FriendLook.mono; d: ring.scribble; stroke: FriendLook.paper; line: 9 }
                            ArtPath { d: ring.scribble; stroke: FriendLook.samFill; line: 4.5 }
                        }
                        Shape {
                            visible: mark.m.kind === "line"
                            preferredRendererType: Shape.CurveRenderer
                            ShapePath {
                                strokeColor: FriendLook.samFill; strokeWidth: 4 * over.size; fillColor: "transparent"
                                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                                PathPolyline {
                                    path: {
                                        if (mark.m.kind !== "line") return []
                                        const p = mark.m.points ?? [], out = []
                                        for (let i = 0; i + 1 < p.length; i += 2) out.push(Qt.point(p[i] * over.width, p[i + 1] * over.height))
                                        return out
                                    }
                                }
                            }
                        }
                        NoteBubble {
                            visible: mark.m.kind === "note"
                            size: over.size
                            text: mark.m.text ?? ""
                            x: Math.max(4, Math.min(over.width - width - 4, over.width * (mark.m.x ?? 0)))
                            y: Math.max(4, Math.min(over.height - height - 4, over.height * (mark.m.y ?? 0)))
                        }
                    }
                }
                // What nobody but the friend may see
                Repeater {
                    model: Give.covered
                    delegate: Rectangle {
                        id: cover
                        required property var modelData
                        x: Math.floor(over.width * modelData.x); y: Math.floor(over.height * modelData.y)
                        width: Math.ceil(over.width * modelData.w); height: Math.ceil(over.height * modelData.h)
                        color: FriendLook.mono ? "#000000" : "#18181B"
                        border.width: 1; border.color: "#FFFFFF"
                        clip: true
                        Accessible.role: Accessible.StaticText
                        Accessible.name: qsTr("Covered")
                        Column {
                            anchors.centerIn: parent
                            width: parent.width - 24
                            spacing: 8
                            visible: cover.width > 60 && cover.height > 44
                            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: cover.height > 90 ? 34 : 24; lineWidth: 1.8; path: FriendLook.icons.lock; color: "#FFFFFF" }
                            Text { visible: cover.height > 90 && cover.width > 110; width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: qsTr("Covered"); color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold; Accessible.ignored: true }
                            Text { visible: cover.height > 150 && cover.width > 190; anchors.horizontalCenter: parent.horizontalCenter; width: Math.min(parent.width, 220); horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; textFormat: Text.PlainText; text: qsTr("%1 has a window open that nobody else may see.").arg(page.who); color: "#D4D4D8"; lineHeight: 1.1; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        }
                    }
                }
                // A note being written: Enter puts it there
                FocusScope {
                    id: editor
                    property real atX: 0
                    property real atY: 0
                    visible: false
                    width: Math.max(220, 190 * over.size); height: box.height + hint.height + 8
                    x: Math.max(4, Math.min(over.width - width - 4, over.width * atX)); y: Math.max(4, Math.min(over.height - height - 4, over.height * atY))
                    function start(x, y) { atX = x; atY = y; words.text = ""; visible = true; words.forceActiveFocus() }
                    function stop() { if (visible) { visible = false; view.forceActiveFocus() } }
                    function send() { if (words.text.trim() !== "") Give.note(atX, atY, words.text); stop() }
                    readonly property bool allowed: page.points && !Give.paused && Give.tool === "note"
                    onAllowedChanged: if (!allowed) stop()
                    Rectangle {
                        id: box
                        width: parent.width; height: Math.max(44, Math.min(190, words.implicitHeight + 24))
                        radius: FriendLook.square ? 0 : 10
                        color: FriendLook.mono ? FriendLook.paper : FriendLook.dk ? "#134E4A" : FriendLook.classic ? "#CDEBE7" : "#F0FDFA"
                        border.width: 2; border.color: FriendLook.accent
                        clip: true
                        TextEdit {
                            id: words
                            x: 14; y: 12; width: parent.width - 28
                            wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText; selectByMouse: true
                            color: FriendLook.mono ? FriendLook.ink : FriendLook.dk ? "#FFFFFF" : "#134E4A"
                            selectionColor: FriendLook.accent; selectedTextColor: FriendLook.onFill
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                            Accessible.name: qsTr("A note for %1").arg(page.who)
                            onTextChanged: if (length > 280) remove(280, length)
                            Keys.onEscapePressed: editor.stop()
                            Keys.onEnterPressed: editor.send()
                            Keys.onReturnPressed: (e) => { if (e.modifiers & Qt.ShiftModifier) e.accepted = false; else editor.send() }
                        }
                        Text { visible: words.text === "" && !words.preeditText; x: 14; y: 12; width: parent.width - 28; elide: Text.ElideRight; text: qsTr("What should they do here?"); color: words.color; opacity: 0.6; font: words.font }
                    }
                    Rectangle {
                        id: hint
                        anchors { top: box.bottom; topMargin: 6 }
                        width: Math.min(tell.implicitWidth + 18, editor.width + 60); height: tell.implicitHeight + 8
                        radius: FriendLook.square ? 0 : 6
                        color: Qt.rgba(0, 0, 0, 0.72)
                        Text { id: tell; anchors.centerIn: parent; width: Math.min(implicitWidth, editor.width + 42); elide: Text.ElideRight; text: qsTr("Enter puts it there, Esc drops it"); color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
            }
        }
        // Not here yet
        Column {
            visible: !view.here && !Give.paused
            anchors.centerIn: parent
            width: Math.min(420, parent.width - 40)
            spacing: 10
            Professor { anchors.horizontalCenter: parent.horizontalCenter; width: 150; height: 150; move: view.broken ? "sad" : "waiting"; loop: !view.broken }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: (view.broken ? qsTr("This computer can’t show %1’s screen. Leave, and try again with a new code.") : qsTr("%1’s screen is on its way…")).arg(page.who); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
        }
        // They paused: nothing is sent, and nothing from here counts
        Rectangle {
            visible: Give.paused
            anchors.fill: parent
            topLeftRadius: wall.topLeftRadius; topRightRadius: wall.topLeftRadius
            color: FriendLook.mono ? Qt.rgba(0, 0, 0, 0.84) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.78)
            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: (e) => e.accepted = true }
            Column {
                anchors.centerIn: parent
                width: Math.min(460, parent.width - 40)
                spacing: 8
                PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 54; lineWidth: 2.6; path: FriendLook.icons.pause; color: "#FFFFFF" }
                Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: qsTr("%1 paused").arg(page.who); color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.Bold; Accessible.role: Accessible.AlertMessage }
                Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: qsTr("Nothing of their screen is shown for now."); color: "#E4E4E7"; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5) }
            }
        }
        // What's worth knowing just now, over the foot of the picture
        Column {
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 12 }
            spacing: 8
            component Pill: Rectangle {
                default property alias inside: row.data
                anchors.horizontalCenter: parent.horizontalCenter
                width: row.implicitWidth + 28; height: 40
                radius: FriendLook.square ? 0 : 10
                color: Theme.t.popSolid
                border.width: 1; border.color: FriendLook.mono ? FriendLook.ink : FriendLook.ringOff
                Row { id: row; anchors.centerIn: parent; spacing: 11 }
            }
            component PillText: Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, wall.width - 260)
                elide: Text.ElideMiddle; textFormat: Text.PlainText
                color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                Accessible.role: Accessible.AlertMessage
            }
            Pill {
                visible: Give.shaky && !Give.paused
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 17; lineWidth: 2.2; path: FriendLook.icons.network; color: FriendLook.warnInk }
                PillText { text: qsTr("The connection is slow just now") }
            }
            Pill {
                visible: page.fileState !== ""
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 17; lineWidth: 2.2; path: page.fileState === "done" ? FriendLook.icons.check : page.fileState === "no" ? FriendLook.icons.cross : FriendLook.icons.file; color: page.fileState === "done" ? FriendLook.okInk : page.fileState === "no" ? FriendLook.warnInk : Theme.t.text }
                PillText {
                    readonly property string name: page.file.name ?? ""
                    text: page.fileState === "asking" ? qsTr("%1 is asked about “%2”…").arg(page.who).arg(name) : page.fileState === "going" ? qsTr("Sending “%1”").arg(name)
                        : page.fileState === "done" ? qsTr("“%1” has arrived").arg(name) : qsTr("%1 doesn’t want “%2”").arg(page.who).arg(name)
                }
                Rectangle {
                    visible: page.fileState === "going"
                    anchors.verticalCenter: parent.verticalCenter
                    width: 130; height: 8; radius: FriendLook.square ? 0 : 4
                    color: FriendLook.track
                    border.width: FriendLook.mono ? 1 : 0; border.color: FriendLook.ink
                    Accessible.role: Accessible.ProgressBar
                    Accessible.name: qsTr("%1 %").arg(Say.number(Math.round((page.file.part ?? 0) * 100)))
                    Rectangle { width: Math.round(parent.width * Math.max(0, Math.min(1, page.file.part ?? 0))); height: parent.height; radius: parent.radius; color: FriendLook.samFill }
                }
                LinkText { visible: page.busy; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Stop", "sending a file"); property string command: "stopFile"; onClicked: Give.stopFile() }
            }
        }
        Timer { running: page.fileState === "done" || page.fileState === "no"; interval: 6000; onTriggered: Give.stopFile() }
        DropArea {
            id: drop
            anchors.fill: parent
            onEntered: (e) => e.accepted = e.hasUrls
            onDropped: (e) => {
                if (!e.hasUrls) return
                if (e.urls.length !== 1) { Give.toast(qsTr("One file at a time, please.")); return }
                const url = String(e.urls[0])
                let path = ""
                try { path = decodeURIComponent(url.replace(/^file:\/\//, "")) } catch (wrong) { path = url.replace(/^file:\/\//, "") }
                if (url.startsWith("file://")) Give.sendFile(path)
                e.accept(Qt.CopyAction)
            }
            Rectangle {
                visible: drop.containsDrag
                anchors.fill: parent; anchors.margins: 10
                radius: FriendLook.heroR
                color: Qt.rgba(0, 0, 0, 0.6)
                border.width: 3; border.color: "#FFFFFF"
                Text { anchors.centerIn: parent; width: parent.width - 60; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: qsTr("Let go to send it to %1").arg(page.who); color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold }
            }
        }
    }
    Rectangle { anchors { left: parent.left; right: parent.right; bottom: bar.top } height: 1; color: FriendLook.line }

    Item {
        id: bar
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 66
        // Words away when they don't all fit (German on a small window)
        readonly property real room: width - 32 - leave.width - 24
        readonly property real need: (page.points ? point.wide + draw.wide + note.wide + 24 : 0) + send.wide + (page.uses ? mine.wide : asks.wide) + 8 + (clear.visible ? clear.implicitWidth + 18 : 0)
        readonly property bool tight: need > room
        Row {
            id: tools
            x: 16; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            ScreenTool { id: point; visible: page.points; compact: bar.tight; toggle: true; ready: !Give.paused; on: Give.tool === "point"; path: FriendLook.icons.hand; text: qsTr("Point"); command: "point"; onClicked: Give.tool = "point" }
            ScreenTool { id: draw; visible: page.points; compact: bar.tight; toggle: true; ready: !Give.paused; on: Give.tool === "draw"; path: FriendLook.icons.pen; text: qsTr("Draw"); command: "draw"; onClicked: Give.tool = "draw" }
            ScreenTool { id: note; visible: page.points; compact: bar.tight; toggle: true; ready: !Give.paused; on: Give.tool === "note"; path: FriendLook.icons.chat; text: qsTr("Write a note"); command: "note"; onClicked: { Give.tool = "note"; Give.toast(qsTr("Press where the note should go.")) } }
            // While they have the mouse: how long still, and the way back
            Rectangle {
                id: mine
                readonly property real wide: hold.implicitWidth + 28 + back.width + 8
                visible: page.uses
                width: hold.implicitWidth + 28; height: 36
                radius: Math.min(Theme.t.pRadius, 7)
                color: FriendLook.samFill
                Row {
                    id: hold
                    anchors.centerIn: parent
                    spacing: 8
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 17; lineWidth: 2; path: FriendLook.icons.hand; color: FriendLook.onFill }
                    Text { text: qsTr("You have the mouse, %1 left").arg(FriendLook.clock(Give.useLeft)); color: FriendLook.onFill; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; Accessible.role: Accessible.StaticText }
                }
            }
            PushButton { id: back; visible: page.uses; height: 36; text: qsTr("Give it back"); property string command: "giveBack"; onClicked: { Give.giveBack(); view.forceActiveFocus() } }
            ScreenTool { id: send; compact: bar.tight; ready: !page.busy; path: FriendLook.icons.file; text: qsTr("Send a file…"); command: "sendFile"; onClicked: Give.chooseFile() }
            ScreenTool { id: asks; visible: !page.uses; compact: bar.tight && !Give.asking; ready: !Give.asking && !Give.paused; path: FriendLook.icons.keys; text: Give.asking ? qsTr("Waiting for %1…").arg(page.who) : qsTr("Ask to use it"); command: "askToUse"; onClicked: Give.askToUse() }
            LinkText { id: clear; visible: page.marks.length > 0 && page.points && !Give.paused; anchors.verticalCenter: parent.verticalCenter; leftPadding: 10; text: qsTr("Clear my marks"); property string command: "clearMarks"; onClicked: Give.clearMarks() }
        }
        PushButton { id: leave; anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } danger: true; text: qsTr("Leave"); property string command: "leave"; onClicked: Give.leave() }
    }
}
