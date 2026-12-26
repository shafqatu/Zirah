import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Language & Region › Typing (canvas board TypingCJK, step "Language &
// Region"): each way to type is a card with what you press and what you
// get ("nihao → 你好"), in the order Ctrl+Space steps through them; the one
// in use is outlined. "Add a way to type" opens the sheet (AddTypingSheet).
// Below: what the top bar shows for it, its flag or letters (canvas board
// "KeyboardFlag", step "Letters instead"), candidates across or down, and
// Shift typing English for a moment.
// Fcitx 5 runs on this computer and nothing you type is sent (no cloud
// pinyin, no Fcitx D-Bus doors: docs/design.md "Typing").
PageHero {
    id: card
    property var host
    hue: "#22C55E"
    padding: 16
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var h: Paint.hue("#22C55E", t, c)
    readonly property var prefs: Appearance.prefs
    function set(key, value) { const why = ControlPanel.setPref(key, value); if (why && host) host.toast(why) }
    readonly property bool letters: (Appearance.topBar || {}).keyboard === "letters"
    // Samples for the cards: what you press, what you get. A language's own
    // keyboard (Urdu, Arabic) has them from the list it was added from
    readonly property var offers: { const o = {}; for (const x of TypingSettings.offers) o[x.id] = x; return o }
    readonly property var samples: ({ pinyin: "nihao → 你好", shuangpin: "nihk → 你好", wbx: "wqvb → 你好", cangjie: "onf vnd → 你好",
                                      mozc: "kaigi → 会議", hangul: "gksrmf → 한글" })
    readonly property var notes: ({ pinyin: qsTr("Shuangpin and Wubi in its options"), mozc: qsTr("Romaji or kana keys"),
                                    hangul: qsTr("Dubeolsik (2-set) keys"), cangjie: qsTr("Traditional characters") })
    // A Chinese, Japanese or Korean way to type or language, and no fonts for it yet
    readonly property bool wantsFonts: {
        if (TypingSettings.fonts) return false
        for (const m of TypingSettings.methods) if (TypingSettings.needsCjkFonts(String(m.lang || ""))) return true
        for (const l of String(card.prefs["region.languages"] || "").split(":")) if (TypingSettings.needsCjkFonts(l)) return true
        return false
    }

    Column {
    width: parent.width
    spacing: 12
    Item {
        width: parent.width; height: head.implicitHeight
        Column {
            id: head
            // (beside the badge, over two lines where the words are longer than English's)
            width: Math.max(180, parent.width - badge.width - 14)
            spacing: 2
            Text { text: qsTr("Typing"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
            Text { text: qsTr("Ctrl+Space switches; the top bar shows which one is on."); width: parent.width; wrapMode: Text.WordWrap; color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Rectangle {
            id: badge
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            width: badgeText.implicitWidth + 20; height: 22; radius: card.c.square ? 0 : 11
            color: card.c.mono ? card.c.bg : Paint.alpha(card.h.mid, 0.14)
            border.width: card.c.mono ? 1 : 0; border.color: card.c.text
            Text { id: badgeText; anchors.centerIn: parent; text: "🔒 " + qsTr("Fcitx 5 · on this computer; nothing you type is sent")
                   color: card.h.ink; font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
        }
    }

    Text {
        visible: !TypingSettings.ready
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("The typing service isn’t running yet. It starts with the desktop.")
        color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
    }
    Text {
        visible: TypingSettings.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: TypingSettings.error
        color: card.c.bad; font.family: card.t.font; font.pixelSize: Theme.fs(12)
    }

    Flow {
        width: parent.width
        spacing: 10
        Repeater {
            model: TypingSettings.methods
            delegate: Rectangle {
                id: way
                required property var modelData
                required property int index
                readonly property bool inUse: modelData.id === TypingSettings.current
                readonly property bool layout: String(modelData.id).startsWith("keyboard-")
                width: 168; height: 128
                radius: card.c.itemRadius
                color: card.c.mono ? card.c.bg : card.c.card
                border.width: inUse ? 2 : 1
                border.color: inUse ? (card.c.mono ? card.c.text : card.c.accent) : card.c.cardBorder
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.name + ", " + modelData.sub + (inUse ? qsTr(", in use") : "")
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: TypingSettings.switchTo(way.modelData.id) }
                Column {
                    x: 12; y: 12
                    width: parent.width - 24
                    spacing: 7
                    Row {
                        spacing: 8
                        Rectangle {
                            visible: !wayFlag.shown
                            width: 30; height: 26; radius: card.c.square ? 0 : 6
                            color: way.inUse ? (card.c.mono ? card.c.text : card.c.accent) : (card.c.mono ? card.c.bg : card.c.fieldBg)
                            border.width: card.c.mono || !way.inUse ? 1 : 0; border.color: card.c.mono ? card.c.text : card.c.cardBorder
                            Text { anchors.centerIn: parent; text: way.modelData.short; color: way.inUse ? (card.c.mono ? card.c.bg : "#FFFFFF") : card.c.text
                                   font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                        }
                        // Its flag, as the top bar shows it (with the tag two from one country get)
                        FlagPicture {
                            id: wayFlag
                            readonly property bool shown: (way.modelData.flag || "") !== "" && ready && !card.letters
                            visible: shown
                            anchors.verticalCenter: parent.verticalCenter
                            code: way.modelData.flag || ""
                            mono: card.c.mono
                            height: 20; width: shown ? Math.round(height * aspect) : 0
                            Text {
                                visible: (way.modelData.tag || "") !== ""
                                anchors { left: parent.right; leftMargin: 2; bottom: parent.bottom; bottomMargin: -2 }
                                text: way.modelData.tag || ""; color: card.c.text
                                font.family: card.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold
                            }
                        }
                        Column {
                            width: way.width - 24 - 38 - 18
                            Text { width: parent.width; elide: Text.ElideRight; text: way.modelData.name; color: card.c.text
                                   font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            Text { width: parent.width; elide: Text.ElideRight; text: way.modelData.sub; color: card.c.muted
                                   font.family: card.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                    }
                    Rectangle {
                        width: parent.width; height: 28; radius: card.c.square ? 0 : 5
                        color: card.c.mono ? card.c.bg : card.c.fieldBg
                        border.width: 1; border.color: card.c.mono ? card.c.text : card.c.cardBorder
                        Text { x: 8; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 16; elide: Text.ElideRight
                               text: card.samples[way.modelData.id] || card.offers[way.modelData.id]?.sample || (way.layout ? "hello → hello" : "")
                               color: card.c.text; font.family: card.t.monoFont || card.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                           text: card.notes[way.modelData.id] || card.offers[way.modelData.id]?.about || (way.layout ? qsTr("Layouts are in Keyboard & Mouse") : "")
                           color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5) }
                }
                // Order and removal (never the last one)
                Text {
                    anchors.right: parent.right; anchors.rightMargin: 10; anchors.top: parent.top; anchors.topMargin: 8
                    visible: TypingSettings.methods.length > 1
                    text: "⋯"; color: card.c.muted; font.pixelSize: 18
                    MouseArea {
                        id: wayMore
                        anchors.fill: parent; anchors.margins: -8
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("More for %1").arg(way.modelData.name)
                        onClicked: {
                            if (!card.host) return
                            const p = mapToItem(card.host.menu, mouseX, mouseY)
                            const items = []
                            if (way.index > 0) items.push({ id: "first", label: qsTr("Make it the first") })
                            items.push({ id: "remove", label: qsTr("Remove") })
                            card.menuTarget = way.modelData.id
                            card.menuAwaiting = true
                            card.host.menu.openAt(p.x, p.y, items)
                        }
                    }
                    HoverTip { target: wayMore; hovered: wayMore.containsMouse; text: qsTr("More") }
                }
            }
        }
        // Add a way to type
        Rectangle {
            width: 168; height: 128
            radius: card.c.itemRadius
            color: "transparent"
            border.width: 1.5; border.color: card.c.divider
            Column {
                anchors.centerIn: parent
                width: parent.width - 24
                spacing: 4
                Text { anchors.horizontalCenter: parent.horizontalCenter; text: TypingSettings.busy !== "" ? "…" : "+"
                       color: card.c.accent; font.pixelSize: Theme.fs(20) }
                Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                       text: TypingSettings.busy === "mozc" ? (TypingSettings.progress > 0 ? qsTr("Getting Mozc… %1%").arg(TypingSettings.progress) : qsTr("Getting Mozc…"))
                           : TypingSettings.busy === "adding" ? qsTr("Adding it…") : qsTr("Add a way to type")
                       color: card.c.accent; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                       text: qsTr("Chinese, Japanese, Korean"); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5) }
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                enabled: TypingSettings.ready && TypingSettings.busy === ""
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Add a way to type")
                onClicked: addSheet.open = true
            }
        }
    }

    // What the top bar shows for the way in use: its flag, or letters as before
    // (the same choice as in Appearance › Top bar)
    Rectangle {
        width: parent.width
        height: Math.max(showHead.implicitHeight, showTiles.height) + 24
        radius: card.c.itemRadius
        color: card.c.mono ? card.c.bg : Paint.alpha(card.h.mid, card.t.dark ? 0.10 : 0.05)
        border.width: 1
        border.color: card.c.mono ? card.c.text : Paint.alpha(card.h.mid, 0.3)
        Column {
            id: showHead
            x: 14; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 28 - showTiles.width - 16
            spacing: 3
            Text { text: qsTr("On the top bar, show"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap
                   text: qsTr("Letters suit people who know the codes, and screens where colour is off. The same choice is in Appearance › Top bar.")
                   color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Row {
            id: showTiles
            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Repeater {
                model: [{ value: "flag", label: qsTr("Its flag") }, { value: "letters", label: qsTr("Letters") }]
                delegate: Rectangle {
                    id: tile
                    required property var modelData
                    readonly property bool on: card.letters === (modelData.value === "letters")
                    readonly property var way: { for (const m of TypingSettings.methods) if (m.id === TypingSettings.current) return m; return null }
                    width: 104; height: 62
                    radius: card.c.itemRadius
                    color: on ? (card.c.mono ? card.c.bg : Paint.alpha(card.c.accent, card.t.dark ? 0.16 : 0.07)) : (tileMouse.containsMouse ? Paint.mix(card.c.card, card.c.text, 0.04) : (card.c.mono ? card.c.bg : card.c.card))
                    border.width: on ? 2 : 1
                    border.color: on ? (card.c.mono ? card.c.text : card.c.accent) : card.c.cardBorder
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label
                    Accessible.checked: on
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 8
                        width: Math.max(36, (tileFlag.visible ? tileFlag.width : tileLetters.width) + 14); height: 26
                        radius: card.c.square ? 0 : 5
                        color: card.t.barSolid
                        border.width: 1; border.color: Paint.alpha(card.t.barText, card.c.mono ? 1 : 0.25)
                        FlagPicture {
                            id: tileFlag
                            visible: tile.modelData.value === "flag" && ready
                            anchors.centerIn: parent
                            code: tile.way && (tile.way.flag || "") !== "" ? tile.way.flag : "here"
                            mono: card.c.mono
                            height: 15; width: Math.round(height * aspect)
                        }
                        Rectangle {
                            id: tileLetters
                            visible: !tileFlag.visible
                            anchors.centerIn: parent
                            width: tileText.implicitWidth + 10; height: 18
                            radius: card.c.square ? 0 : 4
                            color: "transparent"
                            border.width: 1; border.color: Paint.alpha(card.t.barText, card.c.mono ? 1 : 0.45)
                            Text { id: tileText; anchors.centerIn: parent; text: tile.way ? tile.way.short : "EN"; color: card.t.barText
                                   font.family: card.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                        }
                    }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; y: 40; text: tile.modelData.label; color: card.c.text
                           font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: tile.on ? Font.DemiBold : Font.Medium }
                    MouseArea { id: tileMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: ControlPanel.setTopBar("keyboard", tile.modelData.value) }
                }
            }
        }
    }

    // Candidates across or down; Shift for English letters
    Row {
        width: parent.width
        spacing: 18
        Row {
            spacing: 10
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Candidates"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5) }
            Segmented {
                anchors.verticalCenter: parent.verticalCenter
                itemHeight: 26; fontSize: 12
                options: [{ value: "across", label: qsTr("▭▭▭ Across") }, { value: "down", label: qsTr("☰ Down") }]
                current: card.prefs["typing.candidates"] || "across"
                onPicked: (v) => card.set("typing.candidates", v)
            }
        }
        Row {
            spacing: 10
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Shift types English letters for a moment"); color: card.c.text
                   font.family: card.t.font; font.pixelSize: Theme.fs(12.5) }
            Toggle { anchors.verticalCenter: parent.verticalCenter; name: qsTr("Shift types English letters for a moment")
                     checked: card.prefs["typing.shiftLatin"] !== false; onToggled: (on) => card.set("typing.shiftLatin", on) }
        }
    }

    // The fonts for these scripts: an add-on that comes in the background with
    // the first such way to type or language; typing works before it's here
    Row {
        width: parent.width
        spacing: 12
        Text { anchors.verticalCenter: parent.verticalCenter; text: "字あ한"; color: TypingSettings.fonts ? card.c.text : card.c.muted
               font.pixelSize: Theme.fs(18) }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 80 - (fontsButton.visible ? fontsButton.width + 12 : 0)
            spacing: 6
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: {
                    const s = TypingSettings.fontsState
                    if (s === "have") return qsTr("Fonts for Chinese, Japanese and Korean: Noto Sans and Serif CJK, on this computer.")
                    if (s === "getting") return (TypingSettings.fontsProgress > 0 ? qsTr("Getting the fonts for Chinese, Japanese and Korean (55 MB)… %1%.").arg(TypingSettings.fontsProgress)
                                                                                 : qsTr("Getting the fonts for Chinese, Japanese and Korean (55 MB)…"))
                                                + " " + qsTr("Typing works now; until they arrive, candidates may show as boxes.")
                    if (s === "restart") return qsTr("The fonts for Chinese, Japanese and Korean are here; they show after a restart.")
                    if (s === "failed") return TypingSettings.fontsNote
                    if (card.wantsFonts) return qsTr("Chinese, Japanese and Korean letters show as boxes until their fonts are here (55 MB).")
                    return qsTr("Fonts for Chinese, Japanese and Korean come with the first such way to type or language (55 MB). Until then such text may show as boxes.")
                }
                color: TypingSettings.fontsState === "failed" ? card.c.text : card.c.muted
                font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
            }
            // How far the download is
            Rectangle {
                visible: TypingSettings.fontsState === "getting"
                width: Math.min(parent.width, 260); height: 4; radius: card.c.square ? 0 : 2
                color: card.c.mono ? card.c.bg : Paint.alpha(card.h.mid, 0.18)
                border.width: card.c.mono ? 1 : 0; border.color: card.c.text
                Rectangle {
                    height: parent.height; radius: parent.radius
                    color: card.c.mono ? card.c.text : card.h.mid
                    width: TypingSettings.fontsProgress > 0 ? parent.width * TypingSettings.fontsProgress / 100 : parent.width * 0.25
                    // Before the first figure: a short piece sliding along
                    SequentialAnimation on x {
                        running: TypingSettings.fontsState === "getting" && TypingSettings.fontsProgress === 0 && !Theme.reduceMotion
                        loops: Animation.Infinite
                        NumberAnimation { from: 0; to: 195; duration: 1100; easing.type: Easing.InOutQuad }
                        NumberAnimation { from: 195; to: 0; duration: 1100; easing.type: Easing.InOutQuad }
                    }
                }
            }
        }
        PushButton {
            id: fontsButton
            anchors.verticalCenter: parent.verticalCenter
            visible: TypingSettings.fontsState === "" || TypingSettings.fontsState === "failed"
            text: TypingSettings.fontsState === "failed" ? qsTr("Try again") : qsTr("Get the fonts")
            fontSize: 12
            onClicked: TypingSettings.getFonts()
        }
    }

    }

    // The cards' menu (the window's shared one)
    property string menuTarget: ""
    property bool menuAwaiting: false
    Connections {
        target: card.host ? card.host.menu : null
        enabled: card.menuAwaiting
        function onChosen(id) {
            card.menuAwaiting = false
            if (id === "first") TypingSettings.moveFirst(card.menuTarget)
            else if (id === "remove") TypingSettings.remove(card.menuTarget)
        }
        function onClosed() { Qt.callLater(() => card.menuAwaiting = false) }
    }

    AddTypingSheet { id: addSheet; host: card.host }
}
