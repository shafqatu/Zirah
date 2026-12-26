import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The shortcut sheet (keysheet.h; docs/design.md "The shortcut sheet"): while
// Super is held, a drawn keyboard whose keys show what they would do now, or
// the same as a list. Kept open (Super+/) it has a field to find one, and
// takes the keyboard until Escape or a click elsewhere.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    title: qsTr("Shortcuts")
    visible: false
    readonly property int barHeight: Shell.barHeight
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property string up: KeySheet.up
    readonly property bool kept: up === "kept" || (up === "" && wasKept)
    property bool wasKept: false
    onUpChanged: {
        if (up !== "") { const grew = wasKept !== (up === "kept"); wasKept = up === "kept"; if (grew || !plate.visible) rise.restart() }
        plate.measure()
        takeKeys()
        if (up === "held") tell.restart()
        if (up === "") tell.stop()
    }
    // Large text and the screen reader get the list: it's read, not looked up
    readonly property bool listOnly: Theme.textScale >= 1.25 || Reader.state === "on"
    readonly property bool list: listOnly || KeySheet.view === "list"
    readonly property int pad: 10
    readonly property real screenWidth: screen ? screen.width : 1280
    readonly property real screenHeight: screen ? screen.height : 800
    readonly property bool narrow: screenWidth < 1000
    readonly property bool calm: Theme.reduceMotion || GraphicsInfo.api === GraphicsInfo.Software
    width: Math.round(Math.min(1180, screenWidth - 32)) + 2 * pad
    height: Math.max(300, Math.round(screenHeight - barHeight - 12))

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop, 0, Layer.KeyboardNone, "zirah-shortcuts", 6, 0, 0, 0)
        if (up !== "") wasKept = up === "kept"
        presence.ready = true
        takeKeys()
        if (up === "held") tell.restart()
    }
    Presence { id: presence; window: win; shown: KeySheet.up !== ""; linger: 160; onBeforeShow: win.updateInput() }
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
    function updateInput() {
        if (up !== "") Layer.setInputRect(win, plate.x, plate.y, plate.width, plate.height)
        else Layer.setInputRect(win, -8, -8, 1, 1)
    }
    onWidthChanged: updateInput()
    onHeightChanged: updateInput()

    // Held, the keyboard stays with the window in front. Kept open it comes
    // here (exclusive for a moment, or the compositor leaves it where it is)
    function takeKeys() {
        updateInput()
        if (up === "kept") {
            Layer.setKeyboard(win, Layer.KeyboardExclusive)
            settle.restart()
            Qt.callLater(() => { if (win.up === "kept") { find.text = KeySheet.query; find.input.forceActiveFocus() } })
        } else {
            settle.stop()
            Layer.setKeyboard(win, Layer.KeyboardNone)
        }
    }
    Timer { id: settle; interval: 400; onTriggered: if (win.up === "kept") Layer.setKeyboard(win, Layer.KeyboardOnDemand) }
    onActiveChanged: if (!active && up === "kept" && !settle.running) KeySheet.away()

    // For the ears: what the keys do now, once they're held a moment
    Timer {
        id: tell
        interval: 250
        onTriggered: {
            if (Reader.state !== "on" || win.up !== "held") return
            const words = KeySheet.few.map(f => f.caps[f.caps.length - 1] + ": " + f.full).join(". ")
            plate.Accessible.announce(words ? KeySheet.heldCaps.join(" ") + " " + qsTr("and") + " " + words + "." : qsTr("No shortcut uses these together."))
        }
    }
    Connections { target: KeySheet; function onLitChanged() { if (win.up === "held") tell.restart() } }

    component Words: Text {
        property real px: 14
        color: win.t.text
        font.family: win.t.font; font.pixelSize: Theme.fs(px)
        verticalAlignment: Text.AlignVCenter
    }
    component Keys_: Row {
        property var caps: []
        spacing: 5
        Repeater { model: parent.caps; KeyCap { required property string modelData; text: modelData } }
    }
    component Btn: PushButton { implicitHeight: 34; fontSize: 13; visible: win.kept }

    Item {
        id: plate
        anchors.centerIn: parent
        width: parent.width - 2 * win.pad
        height: Math.min(parent.height - 2 * win.pad, head.height + body.height + 35)
        onYChanged: win.updateInput()
        onHeightChanged: win.updateInput()
        function measure() { win.updateInput() }
        visible: opacity > 0
        opacity: win.up !== "" ? 1 : 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durFast } }
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Shortcuts")
        Keys.onEscapePressed: KeySheet.away()

        Glass { anchors.fill: parent; kind: "menu"; radius: Math.round(win.t.popRadius * 1.4) }
        MouseArea { anchors.fill: parent }

        Item {
            id: head
            x: 16; y: 12
            width: parent.width - 32
            height: said.y + said.height > 40 || tools.width + said.implicitWidth > width ? (tools.y + Math.max(tools.height, 34)) : 40
            readonly property bool stacked: win.kept && said.implicitWidth + tools.width + 20 > width
            Row {
                id: said
                height: 36
                spacing: 7
                Keys_ { anchors.verticalCenter: parent.verticalCenter; caps: win.list ? KeySheet.heldCaps.slice(0, 1) : KeySheet.heldCaps }
                Words {
                    anchors.verticalCenter: parent.verticalCenter
                    px: 16; font.weight: Font.DemiBold
                    text: win.kept && KeySheet.query.trim() !== "" ? (KeySheet.hits === 0 ? qsTr("and … nothing is called that") : KeySheet.hits === 1 ? qsTr("one fits: Enter does it") : qsTr("%1 fit").arg(KeySheet.hits))
                        : win.list ? qsTr("and these") : KeySheet.few.length || Object.keys(KeySheet.lit).length ? qsTr("and one of these") : qsTr("and nothing yet: no shortcut uses these together")
                }
            }
            // How to keep it
            Row {
                readonly property var caps: KeySheet.keepCaps.filter(c => KeySheet.heldCaps.indexOf(c) < 0)
                visible: !win.kept && caps.length > 0 && said.width + width + 20 < head.width
                anchors.right: parent.right
                height: 36; spacing: 7
                Keys_ { anchors.verticalCenter: parent.verticalCenter; caps: parent.caps }
                Words { anchors.verticalCenter: parent.verticalCenter; text: qsTr("keeps it open"); opacity: 0.85 }
            }
            Row {
                id: tools
                visible: win.kept
                y: head.stacked ? 40 : 1
                anchors.right: head.stacked ? undefined : parent.right
                width: win.kept ? implicitWidth : 0
                spacing: 8
                Rectangle {
                    width: Math.min(Theme.fs(270), head.width - 8 * 3 - change.width - other.width - shut.width); height: Math.max(34, Theme.fs(34))
                    radius: win.t.popRadius === 0 ? 0 : 8
                    color: win.t.fieldBg
                    border.width: find.input.activeFocus ? 2 : 1
                    border.color: find.input.activeFocus ? win.t.accent : win.t.fieldBorder
                    PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 17; color: win.t.fieldText; path: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 0 0 0 -13M15.5 15.5L20 20" }
                    TextInput {
                        id: find
                        readonly property alias input: find
                        anchors.fill: parent; anchors.leftMargin: 34; anchors.rightMargin: 8
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        color: win.t.fieldText
                        selectionColor: win.t.accent; selectedTextColor: win.t.onAccent
                        font.family: win.t.font; font.pixelSize: Theme.fs(14)
                        onTextChanged: KeySheet.query = text
                        onAccepted: KeySheet.pressFound()
                        Keys.onEscapePressed: if (text !== "") text = ""; else KeySheet.away()
                        Accessible.role: Accessible.EditableText
                        Accessible.name: qsTr("Find a shortcut")
                        Words {
                            anchors.fill: parent
                            visible: find.text === "" && !find.preeditText
                            text: qsTr("What would you like to do?")
                            color: win.t.dark ? win.t.muted : win.mono ? win.t.fieldText : "#4B5563"
                            elide: Text.ElideRight
                        }
                    }
                }
                Btn { id: change; text: win.narrow && head.width < 700 ? qsTr("Change…") : qsTr("Change a shortcut…"); onClicked: KeySheet.change() }
                Btn { id: other; visible: win.kept && !win.listOnly; width: visible ? implicitWidth : 0; text: KeySheet.view === "list" ? qsTr("Keyboard") : qsTr("List"); onClicked: KeySheet.setView(KeySheet.view === "list" ? "keys" : "list") }
                Btn {
                    id: shut; text: "✕"; Accessible.name: qsTr("Close"); onClicked: KeySheet.away()
                    HoverHandler { id: shutHover }
                    HoverTip { target: shut; hovered: shutHover.hovered; text: qsTr("Close") + " (Esc)" }
                }
            }
        }

        Item {
            id: body
            x: 16; y: head.y + head.height + 9
            width: parent.width - 32
            height: win.list ? page.height : board.height + 12 + under.height

            // ---- the keyboard
            Column {
                id: board
                property bool upright: true      // (Q on the left, in every language)
                visible: !win.list
                width: parent.width
                readonly property int gap: win.narrow ? 4 : 5
                // As tall as there's room for
                readonly property real room: win.height - 2 * win.pad - head.height - 35 - 12 - under.height - 5 * gap
                readonly property int slim: win.narrow ? 30 : 42
                readonly property int tall: Math.max(win.narrow ? 40 : 54, Math.min(win.narrow ? 46 : 70, Math.floor((room - 2 * slim) / 4)))
                spacing: gap
                Repeater {
                    id: rowsOf
                    model: win.list ? [] : KeySheet.rows
                    Row {
                        id: keyRow
                        required property var modelData
                        required property int index
                        readonly property bool slim: index < 2
                        readonly property real unit: (board.width - board.gap * (modelData.length - 1)) / 15
                        spacing: board.gap
                        // Whole pixels, and every row ends at the same one
                        function edge(n) {
                            let at = 0
                            for (let i = 0; i < n; ++i) at += modelData[i].width
                            return Math.round(at * unit)
                        }
                        Repeater {
                            model: keyRow.modelData
                            SheetKey {
                                id: one
                                required property var modelData
                                required property int index
                                k: modelData
                                lit: KeySheet.lit[k.key] || null
                                slim: keyRow.slim
                                narrow: win.narrow
                                searching: KeySheet.query.trim() !== ""
                                found: on && KeySheet.found[lit.at] === true
                                width: keyRow.edge(index + 1) - keyRow.edge(index)
                                height: keyRow.slim ? board.slim : board.tall
                                onPressed: if (turns) KeySheet.toggleMod(part); else if (on) KeySheet.press(lit.at)
                                // They light up from Super outwards
                                readonly property real far: Math.hypot((x + width / 2) / board.width * 15 - 2.2, (5 - keyRow.index) * 1.2)
                                SequentialAnimation {
                                    id: up
                                    PropertyAction { target: one; property: "low"; value: 8 }
                                    PauseAnimation { duration: Math.round(one.far * 15) }
                                    NumberAnimation { target: one; property: "low"; to: 0; duration: 170; easing.type: Easing.OutBack }
                                }
                                Connections { target: rise; function onStarted() { if (!win.calm && one.on && !one.held) up.restart() } }
                            }
                        }
                    }
                }
            }
            Timer { id: rise; interval: 10; signal started(); onRunningChanged: if (running) started() }

            Item {
                id: under
                visible: !win.list
                y: board.height + 12
                width: parent.width
                height: win.narrow ? few.height : Math.max(mine.height, rest.height)

                // The app in front, and two that need no Super
                Column {
                    id: mine
                    visible: !win.narrow
                    width: Math.round((parent.width - 26) * 0.75)
                    // Looking for one: what fits, whatever it's held with
                    readonly property bool fitting: KeySheet.fitting.length > 0
                    Words { text: mine.fitting ? qsTr("These fit") : KeySheet.strip.title || ""; font.weight: Font.DemiBold; bottomPadding: 3 }
                    Grid {
                        id: six
                        columns: 3
                        columnSpacing: 20
                        Repeater {
                            model: mine.fitting ? KeySheet.fitting : KeySheet.strip.keys || []
                            SheetRow {
                                required property var modelData
                                s: modelData; keysFirst: true
                                width: Math.floor((mine.width - 40) / 3)
                                searching: KeySheet.query.trim() !== ""; found: mine.fitting; ring: false
                                onPressed: KeySheet.press(s.at)
                            }
                        }
                    }
                }
                Rectangle { visible: !win.narrow; x: mine.width + 13; width: 1; height: parent.height; color: win.t.divider }
                Column {
                    id: rest
                    visible: !win.narrow
                    x: mine.width + 30
                    width: parent.width - x
                    Words { text: KeySheet.strip.otherTitle || ""; font.weight: Font.DemiBold; bottomPadding: 3 }
                    Repeater {
                        model: KeySheet.strip.others || []
                        SheetRow { required property var modelData; s: modelData; keysFirst: true; keysWidth: 78; width: rest.width; searching: KeySheet.query.trim() !== "" }
                    }
                }
                // A small screen: the words that don't fit on the keys
                Grid {
                    id: few
                    visible: win.narrow
                    columns: width < 560 ? 2 : 3
                    width: parent.width
                    columnSpacing: 14
                    flow: Grid.TopToBottom
                    readonly property var some: win.narrow ? KeySheet.few.slice(0, columns * 6) : []
                    rows: Math.ceil(some.length / columns)
                    Repeater {
                        model: few.some
                        SheetRow {
                            required property var modelData
                            s: modelData; px: 13
                            width: Math.floor((few.width - 14 * (few.columns - 1)) / few.columns)
                            searching: KeySheet.query.trim() !== ""; found: KeySheet.found[s.at] === true
                            onPressed: KeySheet.press(s.at)
                        }
                    }
                }
            }

            // ---- the list
            Flickable {
                id: page
                visible: win.list
                width: parent.width
                height: win.list ? Math.min(cols.implicitHeight + 13, win.height - 2 * win.pad - head.height - 35) : 0
                contentHeight: cols.implicitHeight + 13
                interactive: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                clip: interactive
                Rectangle { width: parent.width; height: 1; color: win.t.divider }
                Grid {
                    id: cols
                    y: 13
                    width: parent.width
                    columns: width < 560 ? 1 : width < 900 || Theme.textScale > 1.2 && width < 1100 ? 2 : 4
                    columnSpacing: 22; rowSpacing: 14
                    Repeater {
                        model: win.list ? KeySheet.columns : []
                        Column {
                            id: col
                            required property var modelData
                            width: Math.floor((cols.width - cols.columnSpacing * (cols.columns - 1)) / cols.columns)
                            spacing: 12
                            Repeater {
                                model: col.modelData
                                Column {
                                    id: part
                                    required property var modelData
                                    width: col.width
                                    Words { text: part.modelData.title; font.weight: Font.DemiBold; bottomPadding: 3; leftPadding: 4; Accessible.role: Accessible.Heading }
                                    Repeater {
                                        model: part.modelData.rows
                                        SheetRow {
                                            required property var modelData
                                            s: modelData
                                            // (the app's own have no pictures)
                                            pictures: part.modelData.rows.some(r => r.pic !== "")
                                            width: col.width
                                            activeFocusOnTab: win.kept && can
                                            searching: KeySheet.query.trim() !== ""; found: KeySheet.found[s.at] === true
                                            onActiveFocusChanged: if (activeFocus) page.reveal(this)
                                            onPressed: KeySheet.press(s.at)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                function reveal(item) {
                    const y = item.mapToItem(page.contentItem, 0, 0).y
                    if (y < contentY) contentY = Math.max(0, y - 30)
                    else if (y + item.height > contentY + height) contentY = y + item.height - height
                }
            }
        }
    }
}
