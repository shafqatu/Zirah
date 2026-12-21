import QtQuick
import Zirah.Ui
import Zirah.Dictionary

// The sidebar: the app, the search, the language (when an add-on brought
// one), the words around what you typed (↑ and ↓ move, and the word follows),
// recent words, and how to look up from anywhere.
Item {
    id: side
    property ContextMenu menu: null
    signal openSettings()
    readonly property var t: Theme.t
    function focusSearch() { search.input.forceActiveFocus(); search.input.selectAll() }

    function shortPos(p) {
        return String(p || "").split(", ").map(x => ({ noun: qsTr("n."), verb: qsTr("v."), adjective: qsTr("adj."), adverb: qsTr("adv.") })[x] || x).join(" ")
    }
    function step(d) {
        if (list.count === 0) return
        const i = Math.max(0, Math.min(list.count - 1, (list.currentIndex < 0 ? (d > 0 ? -1 : list.count) : list.currentIndex) + d))
        list.currentIndex = i
        list.positionViewAtIndex(i, ListView.Contain)
        Dictionary.open(Dictionary.words[i].word)
    }

    Column {
        id: topCol
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.margins: 10
        spacing: 8

        Row {
            spacing: 10
            leftPadding: 4; topPadding: 4; bottomPadding: 4
            FxIcon { iconId: "dictionary"; size: 40; anchors.verticalCenter: parent.verticalCenter }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text { text: qsTr("Zirah Dictionary"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Text { text: qsTr("Words, on this computer"); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5) }
            }
        }

        Field {
            id: search
            width: parent.width; height: 34
            placeholder: Dictionary.language === "" ? qsTr("Look up a word") : qsTr("Look up in %1").arg(Dictionary.languageTitle)
            name: qsTr("Look up a word")
            input.leftPadding: 22
            text: Dictionary.query
            onEdited: { Dictionary.query = text; typed.restart() }
            onAccepted: {
                typed.stop()
                if (list.currentIndex >= 0 && list.currentIndex < list.count && Dictionary.words[list.currentIndex].word.toLowerCase().startsWith(text.trim().toLowerCase()))
                    Dictionary.open(Dictionary.words[list.currentIndex].word)
                else Dictionary.open(text)
            }
            // (the text line leaves these keys to the field)
            Keys.onDownPressed: side.step(1)
            Keys.onUpPressed: side.step(-1)
            Keys.onEscapePressed: { if (text !== "") { Dictionary.query = ""; text = "" } }
            PathIcon {
                x: 9; anchors.verticalCenter: parent.verticalCenter
                path: Look.icons.search; size: 13; lineWidth: 2.2; color: Theme.c.muted
            }
            // A pause in typing opens the word when it's in the list as typed
            Timer {
                id: typed
                interval: 380
                onTriggered: {
                    const q = search.text.trim().toLowerCase()
                    if (!q) return
                    for (let i = 0; i < Math.min(Dictionary.words.length, 40); ++i)
                        if (Dictionary.words[i].word.toLowerCase() === q) { Dictionary.open(Dictionary.words[i].word); return }
                }
            }
        }

        Dropdown {
            visible: Dictionary.languages.length > 0
            width: parent.width
            menu: side.menu
            options: [{ value: "", label: qsTr("English") }].concat(Dictionary.languages.map(l => ({ value: l.id, label: l.title })))
            current: Dictionary.language
            onPicked: (v) => Dictionary.setLanguage(v)
        }
    }

    Text {
        id: wordsHead
        anchors.top: topCol.bottom; anchors.topMargin: 10
        x: 18
        text: Dictionary.query.trim() !== "" ? qsTr("Words") : qsTr("Nearby words")
        color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
    }

    ListView {
        id: list
        anchors.top: wordsHead.bottom; anchors.topMargin: 4
        anchors.bottom: bottomCol.top; anchors.bottomMargin: 8
        anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: 10; anchors.rightMargin: 10
        clip: true
        model: Dictionary.words
        currentIndex: Dictionary.shownRow
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        activeFocusOnTab: true
        Keys.onDownPressed: side.step(1)
        Keys.onUpPressed: side.step(-1)
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Words")
        onCountChanged: if (Dictionary.shownRow >= 0) positionViewAtIndex(Dictionary.shownRow, ListView.Contain)
        Connections {
            target: Dictionary
            function onShownRowChanged() {
                list.currentIndex = Dictionary.shownRow
                if (Dictionary.shownRow >= 0) list.positionViewAtIndex(Dictionary.shownRow, ListView.Contain)
            }
        }
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            readonly property bool on: index === list.currentIndex
            // Zirah's Urdu and Pashto words: Nastaliq for Urdu, Naskh for Pashto only
            readonly property var langs: modelData.langs || []
            readonly property string script: langs.length === 0 ? "" : (langs.indexOf("urd") >= 0 ? "urd" : "pus")
            width: list.width; height: script !== "" ? 38 : 30
            radius: Look.rowR
            color: on ? Look.selBg : (mouse.containsMouse ? side.t.sideHover : "transparent")
            Accessible.role: Accessible.ListItem
            Accessible.name: modelData.word + (modelData.pos ? ", " + modelData.pos : "")
            Text {
                x: 9; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - posText.implicitWidth - 18
                text: row.modelData.word
                elide: Text.ElideRight
                color: row.on ? Look.selFg : side.t.sideText
                font.family: row.script !== "" ? Look.scriptFont(row.script) : side.t.font
                font.pixelSize: Theme.fs(row.script === "urd" ? 14 : 13)
                font.weight: row.on && row.script === "" ? Font.DemiBold : Font.Normal
            }
            Text {
                id: posText
                anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.from === "gcide" ? "1913" : side.shortPos(row.modelData.pos)
                color: row.on ? Look.selFg : side.t.sideMuted
                opacity: row.on ? 0.85 : 1
                font.family: side.t.font; font.pixelSize: Theme.fs(10.5)
            }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: { list.currentIndex = row.index; Dictionary.open(row.modelData.word) }
            }
        }
        Text {
            visible: list.count === 0 && Dictionary.hasData
            width: list.width - 16; x: 8; y: 6
            wrapMode: Text.Wrap
            text: Dictionary.query.trim() !== "" ? qsTr("No words start with “%1”.").arg(Dictionary.query.trim()) : ""
            color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    ScrollBar { flickable: list; anchors.right: list.right; anchors.top: list.top; anchors.bottom: list.bottom }

    Column {
        id: bottomCol
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: 10
        spacing: 8

        Item {
            visible: Dictionary.recent.length > 0
            width: parent.width; height: 18
            Text {
                x: 8; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Recent")
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
            Text {
                anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Clear")
                color: Look.link; font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
                MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: Dictionary.clearRecent() }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Clear recent words")
            }
        }
        Flow {
            visible: Dictionary.recent.length > 0
            width: parent.width
            leftPadding: 4
            spacing: 5
            Repeater {
                model: Dictionary.recent.slice(0, 8)
                delegate: Rectangle {
                    id: chip
                    required property string modelData
                    readonly property int colon: modelData.startsWith("freedict-") || modelData.startsWith("zirah-") ? modelData.indexOf(":") : -1
                    readonly property string word: colon > 0 ? modelData.slice(colon + 1) : modelData
                    // Zirah's three: no tag (the word's letters say which); FreeDict's: its language
                    readonly property string tag: colon > 0 && modelData.startsWith("freedict-") ? modelData.slice(9, colon).split("-").filter(c => c !== "eng").join("") : ""
                    readonly property bool arabic: /[\u0600-\u06FF]/.test(word)
                    width: Math.min(chipRow.implicitWidth + 16, bottomCol.width - 8); height: 24
                    radius: Look.square ? 0 : 12
                    color: chipMouse.containsMouse ? side.t.sideHover : Look.chip
                    border.width: 1; border.color: Look.chipBorder
                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 4
                        Text { text: chip.word; color: side.t.sideText; font.family: chip.arabic ? Look.scriptFont("pus") : side.t.font; font.pixelSize: Theme.fs(chip.arabic ? 12.5 : 11.5); elide: Text.ElideRight; width: Math.min(implicitWidth, bottomCol.width - 60); anchors.verticalCenter: parent.verticalCenter }
                        Text { visible: chip.tag !== ""; text: chip.tag; color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                    }
                    MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Dictionary.open(chip.modelData) }
                    Accessible.role: Accessible.Button
                    Accessible.name: chip.word
                }
            }
        }

        // Look up from any app
        Rectangle {
            width: parent.width; height: hintCol.implicitHeight + 18
            radius: Look.ir
            color: Look.tile
            border.width: 1; border.color: Look.cardBorder
            Column {
                id: hintCol
                x: 11; y: 9; width: parent.width - 22
                spacing: 4
                Row {
                    spacing: 6
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.keyboard; size: 13; lineWidth: 2; color: Theme.c.text }
                    Text { text: qsTr("Look up anywhere"); color: Theme.c.text; font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    text: qsTr("Select a word in any app, then press <b>Super+Shift+D</b>.")
                    color: Theme.c.muted; font.family: side.t.font; font.pixelSize: Theme.fs(11); lineHeight: 1.15
                }
            }
        }
    }
}
