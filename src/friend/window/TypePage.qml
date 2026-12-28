import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// The helper types what the friend reads out: a number and the names of three
// pictures, in their own language, or picks the pictures below. A whole code
// can be pasted too.
PageBody {
    id: page
    // The picture that's still missing: 0, 1, 2; 3 when there are three
    readonly property int gap: Give.pictures.length
    // Pictures that stood after one that was taken out: they go back behind it
    property var tail: []
    property bool numbering: true       // the keyboard is in the number
    readonly property string typed: word.text.trim()
    readonly property var hits: gap < 3 && typed !== "" ? Pictures.matching(typed) : Pictures.matching("")
    readonly property bool found: typed !== "" && gap < 3 && hits.length > 0

    function slot(i) { return i < gap ? Give.pictures[i] : i > gap ? tail[i - gap - 1] ?? "" : "" }
    function ask() { if (Give.whole) Give.askToComeIn() }
    /** The keyboard goes where something is missing, or waits for Enter. */
    function next() {
        if (numbering) { number.forceActiveFocus(); return }
        if (gap < 3) word.forceActiveFocus(); else done.forceActiveFocus()
    }
    function pick(id) {
        if (gap >= 3 || !id) return
        word.text = ""
        Give.addPicture(id)
        const later = tail
        tail = []
        for (const t of later) Give.addPicture(t)
        if (Give.number === "") numbering = true
        next()
    }
    function reopen(i) {        // a picture that's there already: choose it again, the later ones stay
        if (i >= gap && i !== gap) return
        if (i < gap) {
            const later = Give.pictures.slice(i + 1).concat(tail)
            for (let k = Give.pictures.length - 1; k >= i; --k) Give.dropPicture(k)
            tail = later
        }
        numbering = false
        word.text = ""
        word.forceActiveFocus()
    }
    function editNumber() { number.text = Give.number; numbering = true; number.forceActiveFocus(); number.selectAll() }
    function leaveNumber() { if (Give.number !== "") numbering = false }
    /** A whole code, from anywhere: true when it was one */
    function whole(text) {
        if (!Give.typed(text)) return false
        tail = []
        word.text = ""
        numbering = false
        next()
        return true
    }
    /** What stands in the word's field now */
    function eat(text) {
        if (whole(text)) return
        if (text.trim() === "") { word.text = ""; return }
        const id = Pictures.exactly(text)
        if (id) {
            const t = Say.fold(text.trim())
            const goesOn = (b) => Pictures.matching(text).some((o) => o !== id && (Say.fold(Pictures.name(o)).startsWith(b) || o.replace(/-/g, " ").startsWith(b)))
            // A whole name is taken at once; where another one begins with it,
            // a space or Enter says that it's whole
            if (!goesOn(t) || (/\s$/.test(text) && !goesOn(t + " "))) { pick(id); return }
        }
        // Several names at once, without their number
        const parts = text.trim().split(/[\s,;·–]+/)
        if (parts.length > 1 && parts.every((p) => Pictures.exactly(p) !== "")) for (const p of parts) pick(Pictures.exactly(p))
    }
    function eatNumber(text) {
        if (whole(text)) return
        // (digits of every kind Zirah writes; QML's expressions don't know \p{Nd})
        const m = text.match(/^\s*([0-9\u0660-\u0669\u06F0-\u06F9\u0966-\u096F\u09E6-\u09EF\uFF10-\uFF19]*)([\s\S]*)$/)
        Give.number = m[1]
        const rest = m[2]
        if (rest === "") return
        number.text = Give.number
        if (Give.number === "") return      // a word before the number: the number first
        leaveNumber()
        next()
        if (rest.trim() !== "" && gap < 3) { word.text = rest.trim(); eat(word.text) }
    }

    note: qsTr("Your friend decides what you may see. You’re responsible for what you do on their computer.")
    link: naming.visible ? "" : Give.me === "" ? qsTr("Say who you are") : qsTr("They’ll read your name as “%1”").arg(FriendLook.plain(Give.me))
    function sayName() { naming.text = Give.me; naming.visible = true; naming.input.forceActiveFocus(); naming.input.selectAll() }
    onLinkClicked: sayName()
    extra: [
        Field {
            id: naming
            function keep() { Give.me = text; visible = false; page.next() }
            visible: false
            width: 170; height: 28
            name: qsTr("The name your friend will read"); placeholder: qsTr("Your name")
            input.maximumLength: 40
            onAccepted: keep()
            Keys.onEscapePressed: { visible = false; page.next() }
        },
        PushButton { visible: naming.visible; height: 28; fontSize: 12.5; text: qsTr("Keep"); enabled: naming.text.trim() !== ""; onClicked: naming.keep() }
    ]
    onEnterPressed: ask()
    Component.onCompleted: { number.text = Give.number; numbering = Give.number === ""; next() }
    Connections {
        target: Give
        function onCodeChanged() { if (!number.activeFocus) number.text = Give.number }
    }

    ProfCard {
        Layout.fillWidth: true
        Layout.preferredHeight: 132
        indent: 26; picture: 122
        move: "hello"
        title: qsTr("What does your friend read out?"); titleSize: 24
        text: qsTr("A number and three pictures. Type the words, or pick them below.")
    }
    Item {
        id: shelf
        Layout.fillWidth: true
        implicitHeight: Math.max(140, Math.min(190, page.room - 132 - 28 - 190))
        RowLayout {
            id: slots
            anchors.fill: parent
            spacing: 14
            component Slot: Rectangle {
                id: frame
                property bool here: false
                property color hue: FriendLook.blue
                property bool filled: false
                Layout.fillWidth: true; Layout.preferredWidth: 100
                Layout.fillHeight: true
                radius: FriendLook.heroR
                color: here ? Theme.c.fieldBg : filled ? FriendLook.hue(hue).soft : FriendLook.card
                border.width: here ? 2 : 1
                border.color: here ? FriendLook.accent : filled ? FriendLook.tileBorder : FriendLook.ringOff
            }
            Slot {
                id: numberSlot
                here: page.numbering; filled: Give.number !== ""
                Accessible.role: Accessible.StaticText
                Accessible.name: filled ? Say.digits(Give.number) : qsTr("The number")
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: if (!page.numbering || !number.activeFocus) page.editNumber() }
                Text {
                    visible: !page.numbering && Give.number !== ""
                    anchors.centerIn: parent
                    width: parent.width - 16
                    horizontalAlignment: Text.AlignHCenter
                    text: Say.digits(Give.number)
                    color: FriendLook.hue(FriendLook.blue).ink
                    font.family: FriendLook.numberFont; font.pixelSize: 84; font.weight: Font.Bold
                    fontSizeMode: Text.HorizontalFit; minimumPixelSize: 30
                    Accessible.ignored: true
                }
                TextInput {
                    id: number
                    visible: page.numbering
                    anchors.centerIn: parent
                    width: parent.width - 24
                    horizontalAlignment: TextInput.AlignHCenter
                    clip: true
                    color: FriendLook.hue(FriendLook.blue).ink
                    selectionColor: FriendLook.accent; selectedTextColor: FriendLook.onFill
                    font.family: FriendLook.numberFont; font.pixelSize: text.length > 3 ? 66 : text === "" ? 48 : 84; font.weight: Font.Bold
                    inputMethodHints: Qt.ImhPreferNumbers
                    cursorDelegate: Rectangle { width: 2; color: FriendLook.accent; visible: number.cursorVisible }
                    Accessible.name: qsTr("The number your friend reads out")
                    onTextEdited: page.eatNumber(text)
                    Keys.onReturnPressed: { page.leaveNumber(); page.next() }
                    Keys.onEnterPressed: { page.leaveNumber(); page.next() }
                    Keys.onSpacePressed: { page.leaveNumber(); page.next() }
                    Keys.onRightPressed: (e) => { if (cursorPosition === text.length && Give.number !== "") { page.leaveNumber(); page.next() } else e.accepted = false }
                    Keys.onTabPressed: (e) => { if (Give.number !== "") { page.leaveNumber(); page.next() } else e.accepted = false }
                }
                Hint { low: page.numbering; visible: page.numbering ? number.text === "" : Give.number === ""; text: qsTr("The number") }
            }
            Repeater {
                model: 3
                delegate: Slot {
                    id: slot
                    required property int index
                    readonly property string picture: page.slot(index)
                    here: !page.numbering && index === page.gap
                    filled: picture !== ""
                    hue: filled ? Pictures.hue(picture) : FriendLook.blue
                    activeFocusOnTab: filled
                    Accessible.role: Accessible.Button
                    Accessible.name: filled ? qsTr("%1, choose it again").arg(Pictures.name(picture)) : hint.text
                    Keys.onReturnPressed: page.reopen(index)
                    Keys.onSpacePressed: page.reopen(index)
                    Rectangle { visible: slot.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: parent.radius + (parent.radius > 0 ? 3 : 0); color: "transparent"; border.width: 2; border.color: FriendLook.accent }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: if (slot.index <= page.gap) page.reopen(slot.index) }
                    Column {
                        visible: slot.filled
                        anchors.centerIn: parent
                        width: parent.width - 12
                        spacing: 6
                        CodePicture { anchors.horizontalCenter: parent.horizontalCenter; size: Math.max(76, Math.min(116, slot.height - 56)); picture: slot.picture }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: slot.filled ? Pictures.name(slot.picture) : ""; elide: Text.ElideRight; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold; Accessible.ignored: true }
                    }
                    Hint { id: hint; low: slot.here; visible: !slot.filled && !(slot.here && word.text !== ""); text: [qsTr("The first picture"), qsTr("The second picture"), qsTr("The third picture")][slot.index] }
                }
            }
            component Hint: Text {
                property bool low: false        // under the field, while one types there
                x: (parent.width - width) / 2
                y: low ? parent.height - height - 18 : (parent.height - height) / 2
                width: parent.width - 28
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(14)
                Accessible.ignored: true
            }
        }
        // One field for the word, in whichever slot is next
        TextInput {
            id: word
            readonly property real cell: (slots.width - 3 * slots.spacing) / 4
            x: (page.gap + 1) * (cell + slots.spacing) + 12
            anchors.verticalCenter: parent.verticalCenter
            width: cell - 24
            visible: !page.numbering && page.gap < 3
            horizontalAlignment: TextInput.AlignHCenter
            clip: true
            maximumLength: 200
            color: Theme.c.fieldText
            selectionColor: FriendLook.accent; selectedTextColor: FriendLook.onFill
            font.family: Theme.t.font; font.pixelSize: Theme.fs(text.length > 12 ? 19 : 26); font.weight: Font.DemiBold
            cursorDelegate: Rectangle { width: 2; color: FriendLook.accent; visible: word.cursorVisible }
            Accessible.name: [qsTr("The first picture"), qsTr("The second picture"), qsTr("The third picture")][Math.min(2, page.gap)]
            onTextEdited: { grid.at = 0; page.eat(text) }
            // Enter takes the word, or the first one that begins like it
            function take() { if (page.typed !== "") page.pick(Pictures.exactly(text) || page.hits[grid.at] || ""); else if (Give.whole) page.ask() }
            Keys.onReturnPressed: take()
            Keys.onEnterPressed: take()
            Keys.onPressed: (e) => {
                if (e.key === Qt.Key_Backspace && text === "") {
                    if (page.gap > 0) page.reopen(page.gap - 1); else page.editNumber()
                    e.accepted = true
                } else if (e.key === Qt.Key_Down && grid.count) { grid.forceActiveFocus(); e.accepted = true }
            }
        }
    }
    PlainCard {
        Layout.fillWidth: true; Layout.fillHeight: true
        Layout.minimumHeight: 190
        Text { id: head; x: 18; y: 14; text: qsTr("Pictures"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
        Text {
            anchors { left: head.right; leftMargin: 10; right: parent.right; rightMargin: 18; baseline: head.baseline }
            elide: Text.ElideRight
            text: page.gap >= 3 ? qsTr("All three are there. Click one above to change it.")
                : page.typed === "" ? qsTr("%1 of them, named in your own language").arg(Say.number(256))
                : page.hits.length === 1 ? qsTr("1 fits “%1”").arg(page.typed) : qsTr("%n fit “%1”", "", page.hits.length).arg(page.typed)
            textFormat: Text.PlainText
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
        GridView {
            id: grid
            property int at: 0          // where Enter would take one
            anchors { left: parent.left; leftMargin: 13; right: parent.right; rightMargin: 13; top: head.bottom; topMargin: 7; bottom: parent.bottom; bottomMargin: 8 }
            readonly property int columns: Math.max(4, Math.round(width / 108))
            cellWidth: Math.floor(width / columns); cellHeight: 112 + Theme.fs(12.5)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: page.hits
            keyNavigationEnabled: false
            activeFocusOnTab: page.gap < 3
            currentIndex: Math.min(at, count - 1)
            onModelChanged: { at = 0; contentY = 0 }
            function walk(to) { if (to >= 0 && to < count) { at = to; positionViewAtIndex(to, GridView.Contain) } }
            Keys.onLeftPressed: walk(at - 1)
            Keys.onRightPressed: walk(at + 1)
            Keys.onUpPressed: if (at >= columns) walk(at - columns); else page.next()
            Keys.onDownPressed: walk(Math.min(count - 1, at + columns))
            Keys.onSpacePressed: page.pick(page.hits[at])
            Keys.onReturnPressed: page.pick(page.hits[at])
            Keys.onEnterPressed: page.pick(page.hits[at])
            Keys.onPressed: (e) => {    // a letter goes on with the word
                if (e.text.length && e.text.charCodeAt(0) > 32 && e.text.charCodeAt(0) !== 127 && !(e.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) && page.gap < 3 && !page.numbering) {
                    word.forceActiveFocus(); word.text += e.text; page.eat(word.text); e.accepted = true
                }
            }
            delegate: Item {
                id: cell
                required property string modelData
                required property int index
                readonly property bool first: index === grid.at && (page.found || grid.activeFocus)
                width: grid.cellWidth; height: grid.cellHeight
                opacity: page.gap < 3 ? 1 : 0.45
                Accessible.role: Accessible.Button
                Accessible.name: Pictures.name(modelData)
                Rectangle {
                    anchors.fill: parent; anchors.margins: 5
                    radius: FriendLook.cardR
                    color: FriendLook.tile
                    border.width: cell.first ? 2 : 1
                    border.color: cell.first ? FriendLook.accent : over.containsMouse && page.gap < 3 ? FriendLook.samFill : FriendLook.ringOff
                    Column {
                        anchors.centerIn: parent
                        width: parent.width - 6
                        spacing: 5
                        CodePicture { anchors.horizontalCenter: parent.horizontalCenter; size: 66; picture: cell.modelData }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: Pictures.name(cell.modelData); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: cell.first ? Font.Bold : Font.Normal; Accessible.ignored: true }
                    }
                }
                MouseArea { id: over; anchors.fill: parent; anchors.margins: 5; hoverEnabled: true; enabled: page.gap < 3; cursorShape: Qt.PointingHandCursor; onClicked: page.pick(cell.modelData) }
            }
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (e) => grid.contentY = Math.max(0, Math.min(Math.max(0, grid.contentHeight - grid.height), grid.contentY - (e.pixelDelta.y || e.angleDelta.y / 2)))
            }
        }
        ScrollBar { flickable: grid; visible: grid.contentHeight > grid.height + 1; anchors { right: parent.right; rightMargin: 3; top: grid.top; bottom: grid.bottom } }
        Text {
            visible: grid.count === 0
            anchors.centerIn: grid
            width: parent.width - 80
            horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            text: qsTr("No picture is called that. Take away a letter or two, or ask for the word again.")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
        }
    }
    // With all three there, Enter asks to come in and Backspace opens the last one again
    Item {
        id: done
        parent: page
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("The code is whole. Press Enter to ask to come in.")
        Keys.onPressed: (e) => {
            if (e.key === Qt.Key_Backspace) { page.reopen(2); e.accepted = true }
            else if ((e.key === Qt.Key_Tab) && !(e.modifiers & Qt.ShiftModifier)) { go.forceActiveFocus(); e.accepted = true }
        }
    }
    // A code pasted with the keyboard somewhere else on the page
    TextInput { id: paste; parent: page; visible: false }
    Shortcut {
        sequences: [StandardKey.Paste]
        enabled: !word.activeFocus && !number.activeFocus && !naming.input.activeFocus
        onActivated: page.pasteCode()
    }
    function pasteCode() { paste.text = ""; paste.paste(); if (!page.whole(paste.text) && page.gap < 3 && !page.numbering) { word.forceActiveFocus(); word.text = paste.text.trim(); page.eat(word.text) } }
    buttons: [
        PushButton { text: qsTr("Back"); property string command: "back"; onClicked: Give.back() },
        PushButton { id: go; primary: true; enabled: Give.whole; text: qsTr("Ask to come in"); property string command: "askToComeIn"; onClicked: page.ask() }
    ]
}
