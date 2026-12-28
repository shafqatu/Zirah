import QtQuick
import Zirah.Ui

// Settings (board AIWindowMore "Settings"): About you (the professor reads it
// before every chat, sealed like the chats), how long chats are kept (with the
// last 30 days drawn), where it runs (this window → the model behind walls ✕
// the internet), and typing.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 110
    property var host: null
    readonly property var st: Ai.status
    readonly property var model: (st.models || []).find(m => m.id === st.model) || ({})
    readonly property var days: visible ? AiHistory.perDay(30) : []
    readonly property int most: Math.max(1, ...days.map(d => d.count))
    readonly property int inMonth: days.reduce((a, d) => a + d.count, 0)

    function open() {
        visible = true
        about.text = AiHistory.about
        card.forceActiveFocus()
    }
    function close() {
        saveAbout()
        visible = false
        if (host) host.settingsOpen = false
    }
    // About you: saved 600 ms after the last key, on leaving the box and on closing
    function saveAbout() {
        aboutTimer.stop()
        if (about.text !== AiHistory.about) AiHistory.setProfile(about.text, AiHistory.ownStyle)
    }
    onVisibleChanged: if (!visible) saveAbout()
    Component.onDestruction: saveAbout()
    Timer { id: aboutTimer; interval: 600; onTriggered: sheet.saveAbout() }
    // Shorter keeping deletes the chats older than that now: asked first
    function keep(n) {
        if (n === AiHistory.keepDays) return
        const goes = n < 0 ? 0 : AiHistory.chats.filter(c => !c.starred && (c.project || "") === "" && c.t < Date.now() / 1000 - n * 86400).length
        if (goes === 0) { AiHistory.keepDays = n; return }
        host.confirm.ask(goes === 1 ? qsTr("Delete 1 older chat?") : qsTr("Delete %1 older chats?").arg(goes),
                         qsTr("Chats older than that are deleted now. Starred chats and chats in a project stay."),
                         qsTr("Delete and keep for less"), () => { AiHistory.keepDays = n })
    }
    function ago(t) {
        const s = Math.max(0, Date.now() / 1000 - t)
        return s < 90 ? qsTr("just now") : s < 5400 ? qsTr("%n minutes ago", "", Math.round(s / 60)) : s < 129600 ? qsTr("%n hours ago", "", Math.round(s / 3600)) : qsTr("%n days ago", "", Math.round(s / 86400))
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, Look.dark ? 0.45 : 0.25) }
    MouseArea { anchors.fill: parent; onClicked: sheet.close(); onWheel: (w) => w.accepted = true }
    Rectangle {
        id: card
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 840)
        height: Math.min(parent.height - 48, 700)
        radius: Look.popR
        color: Look.pop
        border.width: 1; border.color: Look.popBorder
        focus: true
        Keys.onEscapePressed: sheet.close()
        MouseArea { anchors.fill: parent }
        Item {
            id: head
            width: parent.width
            height: 54
            Text { x: 22; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Settings"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
            IconButton { objectName: "settingsClose"; anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; icon: Look.icons.x; iconSize: 15; tip: qsTr("Close"); onClicked: sheet.close() }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
        }
        Flickable {
            id: flick
            anchors.top: head.bottom; anchors.bottom: parent.bottom
            width: parent.width
            contentHeight: cols.implicitHeight + 40
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Row {
                id: cols
                x: 22; y: 18
                width: flick.width - 44
                spacing: 16
                Column {
                    width: (parent.width - 16) * 0.53
                    spacing: 16
                    // About you
                    Card {
                        width: parent.width
                        Heading { icon: Look.icons.user; text: qsTr("About you") }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("The professor reads this before every chat. Kept on this computer, sealed like your chats."); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        Rectangle {
                            width: parent.width
                            height: Math.max(96, about.implicitHeight + 24)
                            radius: Look.ir
                            color: Theme.c.fieldBg
                            border.width: about.activeFocus ? 1.5 : 1
                            border.color: about.activeFocus ? Look.primary : Theme.c.fieldBorder
                            // the frame's edge too: a click anywhere in it starts typing at the end
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.IBeamCursor
                                onPressed: { about.forceActiveFocus(); about.cursorPosition = about.length }
                            }
                            TextEdit {
                                id: about
                                objectName: "aboutYou"
                                x: 12; y: 12
                                width: parent.width - 24
                                // the whole frame: a click below the last line still lands in it
                                height: Math.max(implicitHeight, parent.height - 24)
                                wrapMode: TextEdit.Wrap
                                textFormat: TextEdit.PlainText
                                selectByMouse: true
                                color: Theme.c.fieldText
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                                Accessible.name: qsTr("About you")
                                onTextChanged: { if (length > 1000) remove(1000, length); if (sheet.visible) aboutTimer.restart() }
                                onActiveFocusChanged: if (!activeFocus) sheet.saveAbout()
                                SpellCheck { field: "ask/about-you"; place: qsTr("Ask Professor’s “About you”"); app: "Ask Professor" }
                                Text {
                                    anchors.fill: parent
                                    visible: about.text === ""
                                    wrapMode: Text.Wrap
                                    text: qsTr("e.g. “I’m Sam. I live in Leeds, I garden, and I’m learning Python. Keep it simple.”")
                                    color: Look.muted; font: about.font
                                }
                            }
                        }
                    }
                    // Keep chats for
                    Card {
                        width: parent.width
                        Heading { icon: Look.icons.cal; text: qsTr("Keep chats for") }
                        Grid {
                            width: parent.width
                            columns: 2
                            spacing: 8
                            Repeater {
                                model: [{ n: 1, label: qsTr("A day") }, { n: 7, label: qsTr("A week") }, { n: 30, label: qsTr("A month") }, { n: -1, label: qsTr("Until I delete them") }]
                                delegate: Rectangle {
                                    id: choice
                                    required property var modelData
                                    objectName: "keep_" + modelData.n
                                    readonly property bool on: AiHistory.keepDays === modelData.n
                                    width: (parent.width - 8) / 2
                                    height: 34
                                    radius: Look.ir
                                    color: on ? (Look.mono ? Look.ink : Look.rgba(Look.primary, Look.dark ? 0.2 : 0.08)) : kMouse.containsMouse ? Look.hover : Theme.c.fieldBg
                                    border.width: on && !Look.mono ? 2 : 1
                                    border.color: on ? Look.primary : Theme.c.fieldBorder
                                    Accessible.role: Accessible.RadioButton
                                    Accessible.name: modelData.label
                                    Accessible.checked: on
                                    Rectangle {
                                        x: 12; anchors.verticalCenter: parent.verticalCenter
                                        width: 14; height: 14; radius: Look.square ? 0 : 7
                                        color: "transparent"
                                        border.width: 1.5; border.color: choice.on ? (Look.mono ? Look.paper : Look.primary) : Theme.c.fieldBorder
                                        Rectangle { visible: choice.on; anchors.centerIn: parent; width: 6; height: 6; radius: Look.square ? 0 : 3; color: Look.mono ? Look.paper : Look.primary }
                                    }
                                    Text { x: 34; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 42; elide: Text.ElideRight; text: choice.modelData.label; color: choice.on && Look.mono ? Look.paper : Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                                    MouseArea { id: kMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sheet.keep(choice.modelData.n) }
                                }
                            }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: AiHistory.keepDays === 0 ? qsTr("Chats aren’t kept now. Starred chats and chats in a project are. Private chats never are.")
                                                           : qsTr("Starred chats and chats in a project stay until you delete them. Private chats are never kept.")
                            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        // The last 30 days
                        Row {
                            width: parent.width
                            height: 46
                            spacing: 2
                            Accessible.role: Accessible.Graphic
                            Accessible.name: sheet.inMonth === 1 ? qsTr("1 chat in the last 30 days") : qsTr("%n chats in the last 30 days", "", sheet.inMonth)
                            Repeater {
                                model: sheet.days
                                delegate: Item {
                                    required property var modelData
                                    required property int index
                                    width: (parent.width - 58) / 30
                                    height: parent.height
                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: modelData.count === 0 ? 3 : 6 + (parent.height - 6) * modelData.count / sheet.most
                                        radius: Look.square ? 0 : 1.5
                                        color: Look.mono ? (modelData.kept ? Look.ink : Look.paper) : index === sheet.days.length - 1 ? Look.primary
                                             : Look.rgba(Look.primary, modelData.kept ? (Look.dark ? 0.55 : 0.4) : 0.15)
                                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                    }
                                }
                            }
                        }
                        Item {
                            width: parent.width
                            height: Math.max(countText.implicitHeight, 30)
                            Text {
                                id: countText
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - deleteAll.width - 12
                                wrapMode: Text.Wrap
                                text: qsTr("%1 · %2, sealed with your keyring").arg(sheet.inMonth === 1 ? qsTr("1 chat in the last 30 days") : qsTr("%n chats in the last 30 days", "", sheet.inMonth)).arg(Ai.bytes(AiHistory.bytes))
                                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                            }
                            PushButton {
                                id: deleteAll
                                objectName: "deleteAllChats"
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                danger: true
                                text: qsTr("Delete all…")
                                fontSize: 12.5
                                enabled: AiHistory.count > 0
                                onClicked: sheet.host.confirm.ask(qsTr("Delete every chat?"), AiHistory.count === 1 ? qsTr("It’s deleted from this computer, with its answers. This can’t be undone.") : qsTr("All %n chats are deleted from this computer, starred ones and those in projects too. Projects stay.", "", AiHistory.count),
                                                                  qsTr("Delete all"), () => { AiHistory.clear(); sheet.host.chat.newChat("") })
                            }
                        }
                    }
                }
                Column {
                    width: (parent.width - 16) * 0.47
                    spacing: 16
                    // Where it runs
                    Card {
                        width: parent.width
                        Heading { icon: Look.icons.shield; text: qsTr("Where it runs"); tone: "ok" }
                        Row {
                            width: parent.width
                            spacing: 6
                            Box { width: (parent.width - 44) * 0.26; icon: Look.icons.user; label: qsTr("This window") }
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 2.2; color: Look.muted; path: Look.icons.right }
                            Box { width: (parent.width - 44) * 0.44; icon: Look.icons.chip; label: sheet.model.name ? qsTr("%1, behind walls").arg(sheet.model.name) : qsTr("The model, behind walls"); good: true }
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 2.4; color: Look.tone("bad").ink; path: Look.icons.x }
                            Box { width: (parent.width - 44) * 0.3; icon: Look.icons.wifiOff; label: qsTr("Internet"); dashed: true }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            readonly property real mem: (sheet.st.engine || {}).memMB || 0
                            text: (sheet.st.wallsChecked > 0 ? qsTr("No network for the engine, checked at each start (%1).").arg(sheet.ago(sheet.st.wallsChecked))
                                                            : qsTr("No network for the engine, checked at each start."))
                                  + (mem > 0 ? " " + qsTr("Using %1 GB of this computer’s %2 GB while it’s awake.").arg((mem / 1024).toFixed(1)).arg(Math.round((sheet.st.hardware || {}).memGB || 0)) : "")
                            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        // How much it may use (0.9.11): the slider is in Control Panel › Professor
                        Column {
                            id: memShare
                            readonly property var m: sheet.st.memory || ({})
                            readonly property real total: Math.max(1, (sheet.st.hardware || {}).memGB || 1)
                            readonly property real awake: ((sheet.st.engine || {}).memMB || 0) / 1024
                            function gb(n) { return (Math.round(n * 10) / 10).toLocaleString(Qt.locale(), "f", n % 1 === 0 ? 0 : 1) + " GB" }
                            visible: memShare.m.shareGB !== undefined
                            width: parent.width
                            spacing: 5
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: (memShare.m.chosenGB > 0 ? qsTr("Memory: it may use up to %1 of %2, as you chose.") : qsTr("Memory: it may use up to %1 of %2 (Automatic).")).arg(memShare.gb(memShare.m.shareGB || 0)).arg(memShare.gb(memShare.total))
                                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                            }
                            Rectangle {
                                width: parent.width; height: 8
                                radius: Look.square ? 0 : 4
                                color: Look.mono ? Look.paper : Look.track
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                Accessible.role: Accessible.Graphic
                                Accessible.name: qsTr("Memory: it may use up to %1 of %2.").arg(memShare.gb(memShare.m.shareGB || 0)).arg(memShare.gb(memShare.total))
                                Rectangle { width: parent.width * Math.min(1, (memShare.m.shareGB || 0) / memShare.total); height: parent.height; radius: parent.radius; color: Look.mono ? Look.paper : Look.rgba(Look.primary, 0.35); border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                                Rectangle { visible: memShare.awake > 0; width: parent.width * Math.min(1, memShare.awake / memShare.total); height: parent.height; radius: parent.radius; color: Look.mono ? Look.ink : Look.primary }
                            }
                        }
                        TextLink {
                            objectName: "settingsControlPanel"
                            width: parent.width; wrap: true
                            text: qsTr("Models, memory and what it may see: Control Panel › Professor")
                            onClicked: Ask.openPage("ai")
                        }
                    }
                    // Typing
                    Card {
                        width: parent.width
                        Heading { text: qsTr("Typing") }
                        Item {
                            width: parent.width
                            height: 30
                            Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 60; wrapMode: Text.Wrap; text: qsTr("Enter sends; Shift+Enter starts a new line"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                            FSwitch {
                                objectName: "enterSends"
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                checked: AiHistory.enterSends
                                onToggled: (on) => AiHistory.enterSends = on
                            }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: (AiHistory.enterSends ? "" : qsTr("Ctrl+Enter sends.") + " ")
                                  + qsTr("Ctrl+N new chat · Ctrl+K search · Ctrl+O hand it files · Esc stop · ↑ edit your last question · Ctrl+Shift+S the side sheet")
                            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                            lineHeight: 1.15
                        }
                    }
                }
            }
        }
        ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: flick.bottom }
    }

    component Card: Rectangle {
        default property alias content: inner.data
        height: inner.implicitHeight + 32
        radius: Look.r
        color: Look.mono ? Look.paper : Look.tile
        border.width: 1; border.color: Look.tileBorder
        Column {
            id: inner
            x: 16; y: 16
            width: parent.width - 32
            spacing: 10
        }
    }
    component Heading: Row {
        property string icon: ""
        property string text: ""
        property string tone: ""
        spacing: 8
        PathIcon { visible: parent.icon !== ""; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 1.8; color: parent.tone === "ok" ? Look.tone("ok").ink : (Look.mono ? Look.ink : Look.primary); path: parent.icon }
        Text { text: parent.text; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
    }
    component Box: Rectangle {
        property string icon: ""
        property string label: ""
        property bool good: false
        property bool dashed: false
        height: 62
        radius: Look.square ? 0 : 7
        color: good ? Look.tone("ok").soft : dashed ? "transparent" : (Look.mono ? Look.paper : Look.quote)
        border.width: good ? 2 : 1
        border.color: good ? Look.tone("ok").line : dashed ? Look.dashed : Look.tileBorder
        Column {
            anchors.centerIn: parent
            width: parent.width - 8
            spacing: 4
            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 15; lineWidth: 1.8; color: parent.parent.good ? Look.tone("ok").ink : (Look.mono ? Look.ink : Look.primary); path: parent.parent.icon }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: parent.parent.label; color: parent.parent.good ? Look.tone("ok").ink : Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: parent.parent.good ? Font.DemiBold : Font.Normal }
        }
    }
}
