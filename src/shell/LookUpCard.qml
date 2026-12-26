import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Look up anywhere (Zirah Dictionary's design C; lookup.h): Super+Shift+D
// shows the selected word's first meanings at the top of the screen, from the
// dictionaries on this computer. Type another word and press Enter; Enter
// again (or "Open in Dictionary") opens it in Zirah Dictionary. Esc, or a
// click elsewhere, closes it.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property bool square: classic || mono
    readonly property bool dark: t.dark === true
    readonly property bool shown: LookUp.open
    readonly property var card: LookUp.card
    readonly property bool found: card.found === true
    readonly property string serif: classic || mono ? t.font : "C059"
    readonly property color posInk: mono ? Theme.c.text : (dark ? "#FDBA74" : (t.style === "unix" ? "#7A3E12" : "#9A3412"))
    readonly property color link: mono ? Theme.c.text : (dark ? "#60A5FA" : "#2563EB")
    // Room around the card for its shadow
    readonly property int pad: 12
    width: 460
    height: 470

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop, -1, Layer.KeyboardNone, "zirah-lookup", 120, 0, 0, 0)
        updateInput()
        if (shown) opened()
        presence.ready = true
    }
    // Made at the first Super+Shift+D (MainParts.qml), on the screen while open
    Presence { id: presence; window: win; shown: win.shown }
    // The word in the field is selected, so typing replaces it
    function opened() { field.text = LookUp.word; field.selectAll(); openedFor = 0; Qt.callLater(() => field.forceActiveFocus()) }
    function updateInput() {
        if (shown) Layer.setInputRect(win, 0, 0, width, Math.min(height, cardBox.height + 2 * pad))
        else Layer.setInputRect(win, 0, 0, 1, 1)
        // On demand, as the panels and the launcher: the card gets the keyboard
        // when it opens, and a click elsewhere takes it away and closes it
        Layer.setKeyboard(win, shown ? Layer.KeyboardOnDemand : Layer.KeyboardNone)
    }
    onShownChanged: {
        updateInput()
        if (shown) opened()
        repaint.kick()
    }
    // The selection can be read once the card has the keyboard (Wayland
    // gives it to the window in front only); a moment later, whatever happens
    onActiveChanged: {
        if (active && shown) selTimer.restart()
        if (!active && shown && openedFor > 400) LookUp.close()
    }
    Timer { id: selTimer; interval: 120; onTriggered: LookUp.takeSelection() }
    Timer { running: win.shown; interval: 1500; onTriggered: LookUp.takeSelection() }
    property int openedFor: 0
    Timer { running: win.shown; interval: 450; onTriggered: win.openedFor = 450 }
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
    Connections {
        target: LookUp
        function onChanged() {
            if (!field.activeFocus || field.text === "" || LookUp.state !== "reading") {
                field.text = LookUp.word
                field.selectAll()
            }
            Qt.callLater(win.updateInput)
            repaint.kick()
        }
    }

    function openInDictionary() {
        const w = found ? card.word : (field.text.trim() || LookUp.word)
        Shell.launchArgs("org.zirah.Dictionary", w ? [w] : [])
        LookUp.close()
    }
    function esc(s) { return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }

    Item {
        anchors.fill: parent
        anchors.margins: win.pad
        opacity: win.shown ? 1 : 0

        Glass {
            id: cardBox
            kind: "pop"
            width: parent.width
            height: Math.min(parent.height, col.implicitHeight + 32)
            onHeightChanged: Qt.callLater(win.updateInput)
        }

        FocusScope {
            anchors.fill: cardBox
            focus: true
            Keys.onEscapePressed: LookUp.close()

            Column {
                id: col
                x: 18; y: 16
                width: parent.width - 36
                spacing: 10

                // The search: the word, or another one typed here
                Rectangle {
                    width: parent.width; height: 34
                    radius: win.square ? 0 : 8
                    color: Theme.c.fieldBg
                    border.width: field.activeFocus && !win.square ? 2 : 1
                    border.color: field.activeFocus ? Theme.c.accent : Theme.c.fieldBorder
                    FxIcon { x: 7; anchors.verticalCenter: parent.verticalCenter; iconId: "dictionary"; size: 20 }
                    TextInput {
                        id: field
                        x: 34; width: parent.width - x - hint.width - 14
                        anchors.verticalCenter: parent.verticalCenter
                        clip: true
                        color: Theme.c.fieldText
                        selectionColor: Theme.c.accent
                        selectedTextColor: "#FFFFFF"
                        selectByMouse: true
                        font.family: win.t.font; font.pixelSize: Theme.fs(14)
                        Accessible.name: qsTr("Word to look up")
                        function go() {
                            const w = text.trim()
                            if (w === "") return
                            if (w.toLowerCase() === String(LookUp.word).toLowerCase() && LookUp.state === "done") win.openInDictionary()
                            else LookUp.lookUp(w)
                        }
                        Keys.onReturnPressed: go()
                        Keys.onEnterPressed: go()
                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            visible: field.text === "" && !field.preeditText
                            text: qsTr("Type a word")
                            color: Theme.c.muted
                            font: field.font
                        }
                    }
                    Text {
                        id: hint
                        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Esc")
                        color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
                    }
                }

                // Nothing selected
                Text {
                    visible: LookUp.state === "nothing" || LookUp.state === ""
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: LookUp.state === "nothing" ? qsTr("Nothing is selected. Select a word in any app first, or type one here.") : qsTr("Reading the selected word…")
                    color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    visible: LookUp.state === "missing"
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: qsTr("Zirah Dictionary isn’t installed, so words can’t be looked up here.")
                    color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                }

                // The word
                Column {
                    visible: LookUp.state === "done" && win.found
                    width: parent.width
                    spacing: 8
                    Row {
                        spacing: 10
                        Text {
                            id: wordText
                            text: win.card.word || ""
                            width: Math.min(implicitWidth, col.width - 60)
                            elide: Text.ElideRight
                            color: Theme.c.text
                            font.family: win.serif; font.pixelSize: Theme.fs(28); font.weight: Font.DemiBold
                        }
                        Rectangle {
                            id: sayButton
                            visible: win.card.speech === true
                            anchors.verticalCenter: wordText.verticalCenter
                            width: 30; height: 30; radius: win.square ? 0 : 7
                            color: sayMouse.containsMouse ? Theme.c.hover : "transparent"
                            border.width: 1; border.color: Theme.c.sBorder
                            PathIcon {
                                anchors.centerIn: parent
                                path: "M4 9.5h3.5L12 5.5v13l-4.5-4H4z M15.5 9a4 4 0 0 1 0 6 M18 6.5a7.5 7.5 0 0 1 0 11"
                                size: 14; lineWidth: 2.2
                                color: LookUp.saying ? Theme.c.accent : Theme.c.text
                            }
                            MouseArea { id: sayMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: LookUp.say() }
                            HoverTip { target: sayButton; hovered: sayMouse.containsMouse; text: qsTr("Say “%1”").arg(win.card.word || "") }
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Say “%1”").arg(win.card.word || "")
                        }
                    }
                    Text {
                        visible: text !== ""
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: [win.card.syllables && win.card.syllables !== win.card.word ? win.card.syllables : "", win.card.ipa || ""].filter(x => x).join("  ·  ")
                              + ((win.card.shownFor || "") !== "" ? "  ·  " + qsTr("for “%1”").arg(win.card.shownFor) : "")
                        color: Theme.c.muted; font.family: win.serif; font.pixelSize: Theme.fs(15)
                    }
                    Repeater {
                        model: win.card.senses || []
                        delegate: Column {
                            id: sense
                            required property var modelData
                            required property int index
                            width: col.width
                            spacing: 2
                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                textFormat: Text.StyledText
                                text: "<i><font color=\"" + win.posInk + "\">" + win.esc(sense.modelData.pos || "") + "</font></i>  " + win.esc(sense.modelData.text || "")
                                color: Theme.c.text; font.family: win.serif; font.pixelSize: Theme.fs(15); lineHeight: 1.15
                                maximumLineCount: 4; elide: Text.ElideRight
                            }
                            Text {
                                visible: (sense.modelData.example || "") !== ""
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: "“" + (sense.modelData.example || "") + "”"
                                color: Theme.c.muted; font.family: win.serif; font.pixelSize: Theme.fs(13.5); font.italic: true
                                maximumLineCount: 2; elide: Text.ElideRight
                            }
                        }
                    }
                    Text {
                        visible: (win.card.similar || []).length > 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        linkColor: win.link
                        text: "<font color=\"" + Theme.c.muted + "\">" + qsTr("Similar:") + "</font> "
                              + (win.card.similar || []).map(w => "<a href=\"" + win.esc(w) + "\">" + win.esc(w) + "</a>").join(", ")
                        color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        onLinkActivated: (l) => LookUp.lookUp(l)
                        HoverHandler { cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    }
                }

                // Not here
                Column {
                    visible: LookUp.state === "done" && !win.found
                    width: parent.width
                    spacing: 8
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("“%1” isn’t in the dictionaries on this computer.").arg(LookUp.word)
                        color: Theme.c.text; font.family: win.serif; font.pixelSize: Theme.fs(15)
                    }
                    Text {
                        visible: (win.card.suggestions || []).length > 0
                        width: parent.width
                        wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        linkColor: win.link
                        text: "<font color=\"" + Theme.c.muted + "\">" + qsTr("Did you mean") + "</font> "
                              + (win.card.suggestions || []).map(w => "<a href=\"" + win.esc(w) + "\">" + win.esc(w) + "</a>").join(", ")
                        color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                        onLinkActivated: (l) => LookUp.lookUp(l)
                        HoverHandler { cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("Zirah Dictionary can ask Wiktionary about it.")
                        color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }

                // Open in Dictionary, copy
                Item {
                    visible: LookUp.state === "done" || LookUp.state === "nothing"
                    width: parent.width; height: 30
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: win.found && (win.card.total || 0) > (win.card.senses || []).length
                        readonly property int more: (win.card.total || 0) - (win.card.senses || []).length
                        text: more === 1 ? qsTr("1 more meaning") : qsTr("%1 more meanings").arg(more)
                        color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 8
                        PushButton {
                            visible: win.found
                            text: qsTr("Copy")
                            fontSize: 12.5
                            onClicked: { LookUp.copy(win.card.word); LookUp.close() }
                        }
                        PushButton {
                            primary: true
                            text: qsTr("Open in Dictionary")
                            fontSize: 12.5
                            onClicked: win.openInDictionary()
                        }
                    }
                }
            }
        }
    }
}
