import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.PortalApps

// "Open with" for other apps (the AppChooser portal): the apps that can open
// the file or link, each with its icon (Zirah's own drawn ones), the last one
// chosen first and picked. A click picks, a double click or Enter opens,
// Escape or Cancel says no. The window as Zirah apps draw it: the theme's
// backdrop with the panel floating on it.
Window {
    id: win
    width: 480; height: Math.min(600, 236 + Math.max(2, apps.length) * 58)
    minimumWidth: 400; minimumHeight: 320
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Open With")

    property QtObject answer: null
    property var apps: []                // [{ id, name, icon }]
    property string lastChoice: ""
    property string what: ""             // the file's name or the link
    property string contentType: ""
    property string askingName: ""

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    function alpha(col, a) { const q = Qt.color(col); return Qt.rgba(q.r, q.g, q.b, a) }

    // The last choice first
    readonly property var ordered: {
        const list = apps.slice()
        const i = list.findIndex(a => a.id === lastChoice)
        if (i > 0) list.unshift(list.splice(i, 1)[0])
        return list
    }
    property string chosen: ""
    onOrderedChanged: if (!ordered.some(a => a.id === chosen)) chosen = ordered.length ? ordered[0].id : ""

    property bool answered: false
    function give(choice) {
        if (answered) return
        answered = true
        if (answer) answer.give({ choice: choice })
    }
    onClosing: if (!answered) give("")

    // The window's commands (src/ui/CommandList.qml): the menu button's card (F10), the top bar's menus
    CommandList {
        id: commands
        window: win
        appName: qsTr("Open With")
        helpAbout: "app:org.zirah.FilePicker"
        menus: [commands.stdMenu("file")]
        entries: () => [
            { id: "open", menu: "file", label: qsTr("Open"), shortcut: "Enter", enabled: win.chosen !== "", reason: qsTr("Choose an app first"), words: qsTr("start launch") },
            { id: "cancel", menu: "file", label: qsTr("Cancel"), shortcut: "Esc", words: qsTr("close no") } ]
        onTriggered: (id) => win.run(id)
    }
    function run(id) {
        if (id === "open" && chosen !== "") give(chosen)
        else if (id === "cancel") give("")
    }
    // (not while the menu card is open: its keys are its own)
    Shortcut { sequence: "Escape"; enabled: !commands.shown; onActivated: win.run("cancel") }
    Shortcut { sequences: ["Return", "Enter"]; enabled: win.chosen !== "" && !commands.shown; onActivated: win.run("open") }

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
            active: win.active
            maximized: win.maximized
            commands: commands
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        Panel {
            id: panel
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: frame.width - 2 * frame.gap
            height: frame.height - y - frame.gap

            // What is being opened, by whom
            Row {
                id: head
                x: 18; y: 18
                width: parent.width - 36
                spacing: 14
                Item {
                    width: 46; height: 46
                    FileIcon {
                        anchors.centerIn: parent
                        kind: win.contentType.startsWith("image/") ? "image" : "doc"
                        scale: 46 / 56
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 60
                    spacing: 3
                    Text {
                        width: parent.width
                        elide: Text.ElideMiddle
                        text: win.what !== "" ? qsTr("Open “%1” with").arg(win.what) : qsTr("Open with")
                        color: win.c.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: win.askingName !== "" ? qsTr("%1 asks which app should open it").arg(win.askingName) : qsTr("Choose the app that opens it")
                        color: win.c.muted
                        font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }
            Rectangle { x: 14; width: parent.width - 28; y: head.y + head.height + 14; height: 1; color: win.c.divider }

            ListView {
                id: list
                x: 10; y: head.y + head.height + 22
                width: parent.width - 20
                height: buttons.y - y - 12
                clip: true
                spacing: 2
                model: win.ordered
                boundsBehavior: Flickable.StopAtBounds
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Apps")
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool on: win.chosen === modelData.id
                    width: list.width; height: 54
                    radius: win.square ? 0 : 10
                    color: on ? (win.mono ? win.t.cText : win.alpha(win.t.accent, win.t.dark ? 0.26 : 0.14))
                         : (mouse.containsMouse ? (win.mono ? win.t.cHover : (win.t.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.045))) : "transparent")
                    border.width: on && !win.mono ? 1.5 : 0
                    border.color: win.alpha(win.t.accent, 0.6)
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name
                    Accessible.selected: on
                    AppIcon {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        size: 36
                        appId: row.modelData.id
                        icon: row.modelData.icon || ""
                    }
                    Column {
                        x: 58; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 12
                        spacing: 2
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: row.modelData.name
                            color: row.on && win.mono ? win.t.cBg : win.c.text
                            font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: row.on ? Font.DemiBold : Font.Medium
                        }
                        Text {
                            visible: row.modelData.id === win.lastChoice
                            text: qsTr("Chosen last time")
                            color: row.on && win.mono ? win.t.cBg : win.c.muted
                            font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                    MouseArea {
                        id: mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: win.chosen = row.modelData.id
                        onDoubleClicked: win.give(row.modelData.id)
                    }
                }
                Text {
                    visible: win.ordered.length === 0
                    anchors.centerIn: parent
                    width: parent.width - 40
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("No app here opens this kind of file. Zirah Store may have one.")
                    color: win.c.muted
                    font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
            }
            ScrollBar {
                flickable: list
                anchors.right: parent.right; anchors.rightMargin: 2
                y: list.y; height: list.height
            }

            Row {
                id: buttons
                anchors.right: parent.right; anchors.rightMargin: 16
                y: parent.height - height - 16
                spacing: 8
                PushButton {
                    id: cancelButton
                    text: qsTr("Cancel"); onClicked: win.run("cancel")
                    HoverHandler { id: cancelButtonHover }
                    HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; commands: commands; command: "cancel"; text: qsTr("Cancel") }
                }
                PushButton {
                    id: openButton
                    primary: true; padding: 20; text: qsTr("Open"); enabled: win.chosen !== ""; onClicked: win.run("open")
                    HoverHandler { id: openButtonHover }
                    HoverTip { target: openButton; hovered: openButtonHover.hovered; commands: commands; command: "open"; text: qsTr("Open") }
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
    }
}
