import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Emoji, kaomoji and symbols, Super+. (canvas board TypingClipboardEmoji,
// steps "Emoji", "Kaomoji", "Symbols"; emoji.h). Type to search by name;
// the arrows move, Enter types the one chosen, Tab changes the tab, Esc
// closes. Used often comes first; the skin tone is picked once. What's
// picked is typed in where the cursor was, so the clipboard is untouched.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray" || mono
    readonly property bool shown: Emoji.open
    readonly property bool isEmoji: Emoji.tab === "emoji"
    readonly property int cell: Emoji.tab === "kaomoji" ? 0 : 38
    // Room around the card for its shadow
    readonly property int pad: 12
    width: 424
    height: 494

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop, -1, Layer.KeyboardNone, "zirah-emoji", 160, 0, 0, 0)
        updateInput()
        if (shown) opened()
        presence.ready = true
    }
    // Made at the first Super+. (MainParts.qml), on the screen while open
    Presence { id: presence; window: win; shown: win.shown }
    function opened() { search.text = ""; current = 0; Qt.callLater(() => search.forceActiveFocus()) }
    function updateInput() {
        if (shown) Layer.setInputRect(win, 0, 0, width, height)
        else Layer.setInputRect(win, 0, 0, 1, 1)
        // On demand, as the panels and the launcher: the picker gets the keyboard
        // when it opens, and a click elsewhere takes it away and closes it
        // (exclusive kept it, so a click outside never closed it; 10 Dec 2026)
        Layer.setKeyboard(win, shown ? Layer.KeyboardOnDemand : Layer.KeyboardNone)
    }
    onShownChanged: {
        updateInput()
        if (shown) opened()
        repaint.kick()
    }
    property bool settled: false
    Timer { running: win.shown; interval: 450; onTriggered: win.settled = true }
    onActiveChanged: if (!active && shown && settled) Emoji.close()
    Connections { target: Emoji; function onOpenChanged() { if (!Emoji.open) win.settled = false } }
    Repainter { id: repaint }
    // Super+. (zirah-shell --emoji), the typing menu, the on-screen keyboard
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    // ---- The list: search results, or used often and every group ------------------
    readonly property var found: search.text.trim() !== "" ? Emoji.search(search.text) : []
    readonly property var sections: {
        if (search.text.trim() !== "") return [{ name: qsTr("%1 · %2 found").arg(search.text.trim().toUpperCase()).arg(found.length), items: found }]
        const out = []
        if (isEmoji && Emoji.recent.length > 0) out.push({ name: qsTr("Used often"), items: Emoji.recent })
        for (const g of Emoji.groups) out.push(g)
        return out
    }
    // Every item in order, for the arrows
    readonly property var flat: { const out = []; for (const s of sections) for (const it of s.items) out.push(it); return out }
    property int current: 0
    readonly property var chosen: flat[current] || null
    function move(d) {
        current = Math.max(0, Math.min(flat.length - 1, current + d))
    }

    Item {
        anchors.fill: parent
        anchors.margins: win.pad
        opacity: win.shown ? 1 : 0
        Glass { kind: "pop"; anchors.fill: parent }
        FocusScope {
            anchors.fill: parent
            focus: true
            Keys.onEscapePressed: Emoji.close()
            Keys.onPressed: (e) => {
                const perRow = win.cell > 0 ? Math.floor(grid.width / win.cell) : 1
                if (e.key === Qt.Key_Right) { win.move(1); e.accepted = true }
                else if (e.key === Qt.Key_Left && search.text === "") { win.move(-1); e.accepted = true }
                else if (e.key === Qt.Key_Down) { win.move(perRow); e.accepted = true }
                else if (e.key === Qt.Key_Up) { win.move(-perRow); e.accepted = true }
                else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { if (win.chosen) Emoji.pick(win.chosen.e, win.chosen.n); e.accepted = true }
                else if (e.key === Qt.Key_Tab) {
                    const tabs = ["emoji", "kaomoji", "symbols"]
                    Emoji.tab = tabs[(tabs.indexOf(Emoji.tab) + 1) % 3]; win.current = 0; e.accepted = true
                }
            }

            // Tabs and skin tones
            Item {
                id: top
                x: 12; y: 12; width: parent.width - 24; height: 28
                Rectangle {
                    width: tabRow.implicitWidth + 6; height: 28; radius: win.square ? 0 : 7
                    color: win.mono ? "transparent" : win.t.segBg; border.width: win.mono ? 1 : 0; border.color: win.t.text
                    Row {
                        id: tabRow
                        x: 3; anchors.verticalCenter: parent.verticalCenter
                        Repeater {
                            model: [{ v: "emoji", l: qsTr("Emoji") }, { v: "kaomoji", l: qsTr("Kaomoji") }, { v: "symbols", l: qsTr("Symbols") }]
                            delegate: Rectangle {
                                required property var modelData
                                readonly property bool on: Emoji.tab === modelData.v
                                width: tabText.implicitWidth + 20; height: 22; radius: win.square ? 0 : 5
                                color: on ? (win.mono ? win.t.text : win.t.popSolid) : "transparent"
                                Text { id: tabText; anchors.centerIn: parent; text: parent.modelData.l
                                       color: parent.on && win.mono ? win.t.popSolid : win.t.text
                                       font.family: win.t.font; font.pixelSize: Theme.fs(11.5); font.weight: parent.on ? Font.DemiBold : Font.Normal }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { Emoji.tab = parent.modelData.v; win.current = 0 } }
                                Accessible.role: Accessible.PageTab
                                Accessible.name: modelData.l
                            }
                        }
                    }
                }
                Row {
                    visible: win.isEmoji
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Repeater {
                        model: ["#FFC83D", "#F7DECE", "#F3D2A2", "#D5AB88", "#AF7E57", "#7C533E"]
                        delegate: Rectangle {
                            id: toneDot
                            required property string modelData
                            required property int index
                            readonly property string toneName: [qsTr("No skin tone"), qsTr("Light skin tone"), qsTr("Medium-light skin tone"), qsTr("Medium skin tone"),
                                                                qsTr("Medium-dark skin tone"), qsTr("Dark skin tone")][index]
                            width: 16; height: 16; radius: 8
                            color: modelData
                            border.width: Emoji.tone === index ? 2 : 1
                            border.color: Emoji.tone === index ? (win.mono ? win.t.text : win.t.accent) : Qt.rgba(0, 0, 0, 0.15)
                            MouseArea { id: toneMouse; anchors.fill: parent; anchors.margins: -2; cursorShape: Qt.PointingHandCursor; hoverEnabled: true; onClicked: Emoji.tone = parent.index }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: toneName
                            Accessible.checked: Emoji.tone === index
                            HoverTip { target: toneDot; hovered: toneMouse.containsMouse; text: toneDot.toneName }
                        }
                    }
                }
            }
            // Search
            Rectangle {
                id: field
                x: 12; y: 48; width: parent.width - 24; height: 32
                radius: win.square ? 0 : 7
                color: win.t.fieldBg || win.t.popSolid
                border.width: search.activeFocus ? 2 : 1; border.color: search.activeFocus && !win.mono ? win.t.accent : (win.mono ? win.t.text : win.t.divider)
                Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: "⌕"; color: win.t.muted; font.pixelSize: Theme.fs(14) }
                TextInput {
                    id: search
                    x: 30; width: parent.width - 40; anchors.verticalCenter: parent.verticalCenter
                    color: win.t.fieldText || win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                    onTextChanged: win.current = 0
                    Text { visible: search.text === ""; color: win.t.muted; font: search.font
                           text: win.isEmoji ? qsTr("Search: sun, heart, thumbs up…") : Emoji.tab === "kaomoji" ? qsTr("Search: happy, shrug, bear…") : qsTr("Search: euro, arrow, degree…") }
                    Accessible.role: Accessible.EditableText
                    Accessible.name: qsTr("Search emoji")
                }
            }
            // The list
            Flickable {
                id: grid
                x: 12; y: 88
                width: parent.width - 24
                height: parent.height - 88 - footer.height - (cats.visible ? cats.height + 4 : 0) - 14
                contentHeight: body.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: body
                    width: grid.width
                    spacing: 6
                    Repeater {
                        model: win.sections
                        delegate: Column {
                            id: sec
                            required property var modelData
                            required property int index
                            width: body.width
                            spacing: 3
                            // Where this section starts in the flat list
                            readonly property int base: { let n = 0; for (let i = 0; i < index; ++i) n += win.sections[i].items.length; return n }
                            Text { text: sec.modelData.name.toUpperCase(); color: win.t.muted; font.family: win.t.font
                                   font.pixelSize: Theme.fs(10); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                            Flow {
                                width: parent.width
                                spacing: win.cell > 0 ? 2 : 6
                                Repeater {
                                    model: sec.modelData.items
                                    delegate: Rectangle {
                                        id: cellItem
                                        required property var modelData
                                        required property int index
                                        readonly property bool sel: sec.base + index === win.current
                                        width: win.cell > 0 ? win.cell - 2 : kaoText.implicitWidth + 18
                                        height: win.cell > 0 ? win.cell - 2 : 30
                                        radius: win.square ? 0 : 6
                                        color: sel ? (win.mono ? "transparent" : Qt.alpha(win.t.accent, 0.16)) : cellArea.containsMouse ? win.t.hover : "transparent"
                                        border.width: sel ? 2 : (win.cell > 0 ? 0 : 1)
                                        border.color: sel ? (win.mono ? win.t.text : win.t.accent) : win.t.divider
                                        Text {
                                            id: kaoText
                                            anchors.centerIn: parent
                                            text: cellItem.modelData.e
                                            color: win.t.text
                                            font.family: win.isEmoji ? "Noto Color Emoji" : win.t.font
                                            font.pixelSize: win.isEmoji ? Theme.fs(21) : Theme.fs(win.cell > 0 ? 17 : 13)
                                        }
                                        MouseArea { id: cellArea; anchors.fill: parent; hoverEnabled: true
                                                    onEntered: win.current = sec.base + cellItem.index
                                                    onClicked: Emoji.pick(cellItem.modelData.e, cellItem.modelData.n) }
                                        Accessible.role: Accessible.Button
                                        Accessible.name: modelData.n
                                    }
                                }
                            }
                        }
                    }
                    Text {
                        visible: win.flat.length === 0
                        width: body.width; horizontalAlignment: Text.AlignHCenter; topPadding: 30
                        text: qsTr("Nothing by that name"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
            // The groups, to jump to (emoji, nothing typed)
            Row {
                id: cats
                visible: win.isEmoji && search.text === ""
                x: 12; anchors.bottom: footer.top; anchors.bottomMargin: 4
                spacing: Math.max(2, (parent.width - 24 - Emoji.groups.length * 28) / Math.max(1, Emoji.groups.length - 1))
                height: 28
                Repeater {
                    model: Emoji.groups
                    delegate: Text {
                        id: catIcon
                        required property var modelData
                        required property int index
                        width: 28; height: 28; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                        text: modelData.icon; font.family: "Noto Color Emoji"; font.pixelSize: Theme.fs(15)
                        opacity: catArea.containsMouse ? 1 : 0.7
                        MouseArea { id: catArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        const off = (Emoji.recent.length > 0 ? 1 : 0) + parent.index
                                        const item = body.children[off]
                                        if (item) grid.contentY = Math.min(item.y, Math.max(0, grid.contentHeight - grid.height))
                                    } }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.name
                        HoverTip { target: catIcon; hovered: catArea.containsMouse; text: catIcon.modelData.name }
                    }
                }
            }
            // What's chosen, and Enter
            Rectangle {
                id: footer
                anchors.bottom: parent.bottom; anchors.bottomMargin: 10
                x: 10; width: parent.width - 20; height: 46
                radius: win.square ? 0 : 8
                color: win.mono ? "transparent" : win.t.segBg
                border.width: win.mono ? 1 : 0; border.color: win.t.text
                Text {
                    id: big
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    width: Emoji.tab === "kaomoji" ? Math.min(implicitWidth, 120) : 30
                    elide: Text.ElideRight
                    text: win.chosen ? win.chosen.e : ""
                    color: win.t.text
                    font.family: win.isEmoji ? "Noto Color Emoji" : win.t.font
                    font.pixelSize: win.isEmoji ? Theme.fs(24) : Theme.fs(16)
                }
                Column {
                    anchors.left: big.right; anchors.leftMargin: 10; anchors.right: enterCap.left; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    Text { width: parent.width; elide: Text.ElideRight; text: win.chosen ? win.chosen.n : ""; color: win.t.text
                           font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: win.chosen && win.chosen.k ? win.chosen.k : ""
                           color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(10.5) }
                }
                Rectangle {
                    id: enterCap
                    anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                    width: 40; height: 30; radius: win.square ? 0 : 5
                    color: win.t.popSolid; border.width: 1; border.color: win.t.divider
                    Column { anchors.centerIn: parent
                             Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Enter"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(8.5); font.weight: Font.Bold }
                             Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("types it"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(8) } }
                }
            }
        }
    }
}
