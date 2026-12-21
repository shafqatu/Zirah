import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Ask

// Ask Professor, as on the boards: one panel floating on the theme's backdrop
// like USB Maker, with the conversation (ChatView) or the past answers
// (HistoryView); New and History in the title bar.
Window {
    id: win
    width: 680; height: 680
    minimumWidth: 480; minimumHeight: 480
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: page === "history" ? qsTr("Ask Professor · Past answers") : qsTr("Ask Professor")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // chat | history
    property string page: "chat"
    property alias confirm: confirmDialog

    // A short message at the bottom
    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    // ---- what a start asks for (main.cpp, or a later start) ----
    property bool wantSelection: false
    property string pendingQuestion: ""
    function askWhenReady(question) {
        if (question === "") return
        if (!Ai.checked) { pendingQuestion = question; return }
        pendingQuestion = ""
        if (chat.canAsk && !chat.answering) chat.send(question)
        else chat.setQuestion(question)
    }
    // The selected text can be read once this window has the keyboard
    // (Wayland gives the selection to the window in front only)
    function takeSelection() {
        if (!wantSelection) return
        wantSelection = false
        selFallback.stop()
        chat.handSelection()
        const q = pendingQuestion
        pendingQuestion = ""
        askWhenReady(q)
    }
    Timer { id: selTimer; interval: 150; onTriggered: win.takeSelection() }
    Timer { id: selFallback; interval: 2500; onTriggered: win.takeSelection() }
    onActiveChanged: if (active && wantSelection) selTimer.restart()
    Connections {
        target: Ask
        function onRequest(what) {
            if (what.stop) { chat.stop(); return }
            if (what.history) { win.page = "history"; return }
            win.page = "chat"
            // His card's "Open in a window": the same conversation, carried on here
            if (what.carryOn) { chat.carryOn(); chat.focusInput(); return }
            if (what.selection) {
                win.wantSelection = true
                win.pendingQuestion = what.question || ""
                if (win.active) selTimer.restart()
                selFallback.restart()
                return
            }
            win.askWhenReady(what.question || "")
            chat.focusInput()
        }
    }
    Connections {
        target: Ai
        function onChanged() { if (Ai.checked && win.pendingQuestion !== "" && !win.wantSelection) win.askWhenReady(win.pendingQuestion) }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; onActivated: { win.page = "chat"; chat.newConversation() } }
    Shortcut { sequence: "Ctrl+H"; onActivated: win.page = win.page === "history" ? "chat" : "history" }
    Shortcut { sequence: "Ctrl+O"; enabled: win.page === "chat"; onActivated: chat.openPicker() }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active || Ask.demo !== ""
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                IconButton {
                    icon: Look.icons.plus
                    tip: qsTr("New question (Ctrl+N)")
                    color: win.t.titleClear ? win.t.winText : win.t.toolText
                    onClicked: { win.page = "chat"; chat.newConversation() }
                }
                IconButton {
                    icon: Look.icons.history
                    tip: qsTr("Past answers (Ctrl+H)")
                    active: win.page === "history"
                    color: win.t.titleClear ? win.t.winText : win.t.toolText
                    onClicked: win.page = win.page === "history" ? "chat" : "history"
                }
            }
        }

        Panel {
            id: panel
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: frame.width - 2 * frame.gap
            height: frame.height - y - frame.gap

            ChatView {
                id: chat
                anchors.fill: parent
                visible: win.page === "chat"
                host: win
            }
            Loader {
                anchors.fill: parent
                active: win.page === "history"
                sourceComponent: HistoryView { host: win }
            }
        }

        // A short message, above the field
        Rectangle {
            visible: win.message !== ""
            anchors.horizontalCenter: panel.horizontalCenter
            anchors.bottom: panel.bottom; anchors.bottomMargin: 64
            width: Math.min(panel.width - 40, toastText.implicitWidth + 28)
            height: toastText.implicitHeight + 16
            radius: Look.square ? 0 : 8
            color: Look.mono ? Look.paper : (Look.dark ? "#F4F4F5" : "#1E293B")
            border.width: Look.mono ? 1 : 0
            border.color: Look.ink
            Text {
                id: toastText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, panel.width - 68)
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                text: win.message
                color: Look.mono ? Look.ink : (Look.dark ? "#18181B" : "#FFFFFF")
                font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
            }
            MouseArea { anchors.fill: parent; onClicked: win.message = "" }
        }

        ConfirmDialog { id: confirmDialog }
    }

    // ---- pictures of the design's steps (--demo STEP with ZIRAH_AI_SAMPLE) ----
    readonly property var demoNote: ({ kind: "text", label: qsTr("Selected in Notes"), from: "selection", ok: true, cut: false,
        text: "Need: tent, two sleeping bags, the camp stove and gas, torch and spare batteries, first-aid kit, sun cream, rain jackets, water filter, a cool box with ice for Saturday, plates and the big pan.",
        size: 214 })
    Timer {
        id: demoTimer
        interval: 200
        onTriggered: {
            const step = Ask.demo
            if (step === "answer" || step === "confirm") chat.send(qsTr("How do I share my screen in a Huddle Meet call?"))
            else if (step === "handing" || step === "drop") { chat.hand(win.demoNote); chat.send(qsTr("Is anything missing from this list for two nights of camping?")) }
            else if (step === "handed") { chat.hand(win.demoNote); chat.setQuestion("") }
            else if (step === "waking") { chat.demoWaking(qsTr("How do I share my screen in a Huddle Meet call?")) }
            else if (step === "refused") chat.dragInfo = { name: "beach.jpg", why: qsTr("beach.jpg isn’t a text file. Ask Professor reads text, Markdown and code; for a PDF or a picture, copy the words you need and paste them here.") }
            else if (step === "picker") chat.openPicker()
            else if (step === "error") chat.demoFailed(qsTr("Why does my laptop get warm?"), qsTr("The AI stopped before answering: the model ran out of memory. Close a few apps, or choose a smaller model in Control Panel › AI Assistant."))
            else if (step === "history") win.page = "history"
            if (step === "drop") demoLater.restart()
            if (step === "confirm") demoLater.restart()
        }
    }
    Timer {
        id: demoLater
        interval: 2600
        onTriggered: {
            if (Ask.demo === "drop") chat.dragInfo = { name: "packing-list.txt", bytes: 3012, folder: "Documents", why: "" }
            if (Ask.demo === "confirm") chat.use(0, 1)
        }
    }
    Component.onCompleted: if (Ask.demo !== "") demoTimer.start()
}
