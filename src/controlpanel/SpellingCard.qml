import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Language & Region › Spelling (the canvas board
// "SpellingAround", approved 21 Dec 2026): one switch, a line to try it on,
// each of the person's languages with its word list or why it has none,
// "Words I added" (WordsSheet) and the places where spelling was turned off.
// What it shows comes from the spelling service (src/spell) through
// Zirah.Ui's Spelling; the switch and English's spellings are shell.json
// prefs ("spelling.on", "spelling.english") the service follows.
// 0.9.7 (board SpellingPacks): a pack on its way shows how far, the
// spelling-only languages say their pack is the list alone, and "Add a
// language for spelling…" opens Add a language at those Zirah can check.
Card {
    id: card
    property var host
    signal addForSpelling()
    function mb(bytes) { return bytes >= 10e6 ? Math.round(bytes / 1e6) : (bytes / 1e6).toFixed(1) }
    // The spelling-only languages there are packs for, by name (the add-on
    // catalog's: none on development images; 0.9.7 holds Hebrew's and
    // Galician's back for a legal check)
    readonly property var spellingOnly: {
        const names = { ru_RU: qsTr("Russian"), uk_UA: qsTr("Ukrainian"), el_GR: qsTr("Greek"), he_IL: qsTr("Hebrew"),
                        eu_ES: qsTr("Basque"), gl_ES: qsTr("Galician"), sw_KE: qsTr("Swahili") }
        return Object.keys(names).filter((code) => TypingSettings.spellingOnlyPack(code)).map((code) => names[code])
    }
    padding: 16
    spacing: 10
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool on: Appearance.prefs["spelling.on"] !== false
    readonly property string english: Appearance.prefs["spelling.english"] || ""
    function set(key, value) { const why = ControlPanel.setPref(key, value); if (why && host) host.toast(why) }
    Component.onCompleted: { Spelling.refresh(); Spelling.loadWords() }
    // A language added, taken away or moved: ask again. Apps let go of the
    // spelling service after a quiet minute, so its "changed" wouldn't reach
    // a Control Panel that has been open that long (the card kept its old
    // languages); asking holds the line open while the service reads them
    readonly property string languageCodes: Region.languages.map((l) => l.code).join(":")
    onLanguageCodesChanged: Spelling.refresh()

    // ---- the title and the switch
    Item {
        width: parent.width; height: 40
        Rectangle {
            id: icon
            anchors.verticalCenter: parent.verticalCenter
            width: 36; height: 36
            radius: card.c.square ? 0 : 9
            color: card.c.mono ? "#FFFFFF" : card.t.dark ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.16) : Paint.alpha(card.c.bad, 0.1)
            border.width: card.c.mono ? 1 : 0; border.color: card.c.text
            Text { x: 6; y: 5; text: "abc"; color: card.c.text; font.family: "DejaVu Serif"; font.pixelSize: 11; font.weight: Font.Bold }
            PathIcon { x: 5; y: 14; size: 26; lineWidth: 1.8; path: "M2 16 q2.5 -4 5 0 t5 0 t5 0 t5 0"; color: card.c.bad }
        }
        Column {
            anchors.left: icon.right; anchors.leftMargin: 12
            anchors.right: swLabel.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text { text: qsTr("Spelling"); color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap
                   text: qsTr("Zirah apps, Zirah Office and Firefox mark words they don’t know, in all of your languages at once.")
                   color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Text {
            id: swLabel
            anchors.right: sw.left; anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Check spelling as I write")
            color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
        }
        Toggle {
            id: sw
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            checked: card.on
            name: swLabel.text
            onToggled: (v) => card.set("spelling.on", v)
        }
    }

    // ---- a line to try it on
    Item {
        width: parent.width; height: 40
        opacity: card.on ? 1 : 0.5
        Text { width: 70; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Try it"); color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12) }
        Field {
            x: 82; width: parent.width - 82; height: 40
            placeholder: qsTr("Write a few words in your languages")
            name: qsTr("Try it")
            spellcheck: true; spellApp: "Control Panel"
            input.font.pixelSize: Theme.fs(14)
        }
    }

    // ---- each language: its list, or why there's none
    Column {
        width: parent.width
        Repeater {
            model: Spelling.languages.filter((l) => l.state !== "unneeded")
            delegate: Item {
                id: row
                required property var modelData
                readonly property string code: modelData.code
                readonly property bool isEnglish: code.split("_")[0] === "en"
                // Its pack: on its way (TypingSettings.packs: getting, how far), or a try that failed
                readonly property var fetch: modelData.pack ? (TypingSettings.packs[modelData.pack] || null) : null
                readonly property bool getting: modelData.state === "pack" && !!fetch && fetch.state === "getting"
                readonly property bool listOnly: !!modelData.pack && TypingSettings.spellingOnlyPack(code)
                readonly property string kind: modelData.state === "ready" || modelData.state === "apps" ? "ok" : modelData.state === "pack" ? "warn" : "none"
                width: parent.width
                height: Math.max(44, detailCol.implicitHeight + 12)
                Rectangle { width: parent.width; height: 1; color: card.c.divider }
                Text {
                    id: name
                    width: 118; anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    text: row.modelData.name
                    color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Column {
                    id: detailCol
                    anchors.left: name.right; anchors.leftMargin: 12
                    anchors.right: tail.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5
                Text {
                    id: detail
                    width: parent.width
                    wrapMode: Text.Wrap; lineHeight: 1.15
                    color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                    text: {
                        if (row.isEnglish) return (row.modelData.list || "") === "en_US"
                            ? qsTr("Word list comes with Zirah · American spellings: color, organize")
                            : qsTr("Word list comes with Zirah · British spellings: colour, organise")
                        if (row.getting) {
                            const size = row.fetch.size || 0, pc = row.fetch.progress || 0
                            const what = row.listOnly ? qsTr("Getting its spelling pack") : qsTr("Getting its language pack")
                            return size > 0 ? qsTr("%1 · %2 of %3 MB").arg(what).arg(card.mb(size * pc / 100)).arg(card.mb(size))
                                 : pc > 0 ? qsTr("%1 · %2%").arg(what).arg(pc) : what + "…"
                        }
                        if (row.modelData.state === "pack" && row.fetch && row.fetch.state === "password")
                            return qsTr("Its pack needs an administrator’s password; Get it asks again")
                        if (row.modelData.state === "pack" && row.fetch) return qsTr("Its pack didn’t come; Get it tries again")
                        if (row.modelData.state === "apps") return qsTr("Came with its language pack · in Zirah apps only; Office and Firefox can’t check it yet")
                        if (row.modelData.state === "ready" && row.listOnly) return qsTr("Came with its spelling pack · Zirah apps, Office and Firefox check it")
                        if (row.modelData.state === "ready") return qsTr("Came with its language pack")
                        if (row.modelData.state === "pack" && row.listOnly) return qsTr("Comes with its spelling pack, which isn’t on this computer yet")
                        if (row.modelData.state === "pack") return qsTr("Comes with its language pack, which isn’t on this computer yet")
                        return qsTr("No good free word list exists yet, so its words are never marked wrong.")
                    }
                }
                // How far (a straight bar: no spinner)
                Rectangle {
                    visible: row.getting
                    width: Math.min(300, parent.width); height: 6
                    radius: card.c.square ? 0 : 3
                    color: card.c.mono ? "#FFFFFF" : Paint.alpha(card.c.text, card.t.dark ? 0.14 : 0.1)
                    border.width: card.c.mono ? 1 : 0; border.color: card.c.text
                    Rectangle {
                        width: parent.width * Math.max(0.03, Math.min(1, (row.fetch ? row.fetch.progress || 0 : 0) / 100)); height: parent.height
                        radius: parent.radius
                        color: card.c.mono ? card.c.text : card.c.accent
                    }
                    Accessible.role: Accessible.ProgressBar
                    Accessible.name: detail.text
                }
                }
                Row {
                    id: tail
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    Dropdown {
                        visible: row.isEnglish
                        anchors.verticalCenter: parent.verticalCenter
                        width: 110; height: 26; fontSize: 12
                        menu: card.host ? card.host.menu : null
                        options: [{ value: "en_GB", label: qsTr("British") }, { value: "en_US", label: qsTr("American") }]
                        current: card.english !== "" ? card.english : (row.modelData.list || "en_GB")
                        onPicked: (v) => card.set("spelling.english", v)
                    }
                    PushButton {
                        visible: row.modelData.state === "pack" && !row.getting
                        anchors.verticalCenter: parent.verticalCenter
                        height: 26; fontSize: 12; padding: 10
                        text: qsTr("Get it")
                        onClicked: TypingSettings.getLanguagePack(row.code)
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        height: 22; width: chip.implicitWidth + 20
                        radius: card.c.square ? 0 : 11
                        readonly property color hue: row.kind === "ok" ? card.c.ok : row.kind === "warn" ? card.c.warn : card.c.muted
                        color: card.c.mono ? "#FFFFFF" : Paint.alpha(hue, card.t.dark ? 0.2 : 0.13)
                        border.width: card.c.mono ? 1 : 0; border.color: card.c.text
                        Text {
                            id: chip
                            anchors.centerIn: parent
                            text: row.kind === "ok" ? qsTr("Ready") : row.getting ? qsTr("On its way") : row.kind === "warn" ? qsTr("Not here yet") : qsTr("No word list")
                            color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                        }
                    }
                }
            }
        }
    }

    // ---- the languages Zirah checks though it isn't in them (spelling-only packs)
    Row {
        visible: card.spellingOnly.length > 0
        width: parent.width
        spacing: 12
        Rectangle {
            id: addSpelling
            width: addText.implicitWidth + 24; height: 28
            radius: card.c.itemRadius
            color: addMouse.containsMouse ? card.c.hover : "transparent"
            border.width: 1.5; border.color: card.c.divider
            Text { id: addText; anchors.centerIn: parent; text: "+  " + qsTr("Add a language for spelling…"); color: card.c.accent
                   font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
            MouseArea {
                id: addMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                enabled: !Region.busy
                onClicked: card.addForSpelling()
            }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Add a language for spelling")
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - addSpelling.width - 12
            wrapMode: Text.Wrap
            text: qsTr("%1: checked here even though Zirah’s menus aren’t in them yet.", "%1: languages, such as Russian, Greek")
                  .arg(card.spellingOnly.join(qsTr(", ", "between the names of languages")))
            color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    // ---- Words I added, and where it's off
    Grid {
        width: parent.width
        columns: Spelling.offFields.length > 0 ? 2 : 1
        spacing: 10
        // (an inline component sees no id of the card: Theme directly)
        component SmallTile: Rectangle {
            id: tile
            property string icon: ""
            property string title: ""
            property string sub: ""
            property string button: ""
            signal clicked()
            width: (parent.width - (parent.columns - 1) * 10) / parent.columns
            height: Math.max(52, tileCol.implicitHeight + 20)
            radius: Theme.c.itemRadius
            color: Theme.c.mono ? Theme.c.bg : Paint.alpha(Theme.c.text, Theme.t.dark ? 0.05 : 0.035)
            border.width: 1; border.color: Theme.c.cardBorder
            PathIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; path: tile.icon; color: Theme.c.text }
            Column {
                id: tileCol
                x: 40; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - tileButton.width - 22
                Text { width: parent.width; elide: Text.ElideRight; text: tile.title; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: tile.sub; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            PushButton {
                id: tileButton
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                height: 28; fontSize: 12; padding: 12
                text: tile.button
                onClicked: tile.clicked()
            }
        }
        SmallTile {
            icon: "M5 4h11a3 3 0 0 1 3 3v13H8a3 3 0 0 1-3-3z M5 17a3 3 0 0 1 3-3h11 M12 7v5 M9.5 9.5h5"
            title: qsTr("Words I added")
            sub: Spelling.words.length === 0 ? qsTr("None yet · Office and Firefox will use them too")
               : Spelling.words.length === 1 ? qsTr("1 word · Office and Firefox use it too")
               : qsTr("%n words · Office and Firefox use them too", "", Spelling.words.length)
            button: qsTr("Edit…")
            onClicked: wordsSheet.open = true
        }
        SmallTile {
            visible: Spelling.offFields.length > 0
            icon: "M4 20l4-1 11-11-3-3L5 16z M14 6l3 3 M3 3l18 18"
            title: Spelling.offFields.length === 1 ? qsTr("Turned off in one place") : qsTr("Turned off in %n places", "", Spelling.offFields.length)
            sub: Spelling.offFields.length === 1
                 ? qsTr("%1, since you chose “Don’t check spelling here”").arg(Spelling.offFields[0].place || Spelling.offFields[0].field)
                 : Spelling.offFields.map((f) => f.place || f.field).join(qsTr(", ", "between the names of places"))
            button: qsTr("Turn back on")
            onClicked: { for (const f of Spelling.offFields) Spelling.turnBackOn(f.field) }
        }
    }

    WordsSheet { id: wordsSheet; host: card.host }
}
