import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// "Add a way to type" (canvas board TypingCJK, step "Add Chinese"): the
// language first (Chinese, Japanese, Korean), then its ways, each with an
// example and its size. Zirah's own ways are on this computer already;
// Mozc (Japanese) and the CJK fonts are signed add-ons for everyone on the
// computer, so they ask an administrator's password once. Cloud pinyin,
// which sends what you type to a web service, is never offered.
NetSheet {
    id: sheet
    cardWidth: 720
    readonly property var offers: TypingSettings.offers
    property string lang: "zh"
    property string picked: ""
    readonly property var langs: [{ value: "zh", label: qsTr("Chinese") }, { value: "ja", label: qsTr("Japanese") }, { value: "ko", label: qsTr("Korean") }]
    readonly property var shown: offers.filter((o) => o.lang === lang)
    readonly property var choice: { for (const o of offers) if (o.id === picked) return o; return null }
    onOpenChanged: if (open) { TypingSettings.refresh(); picked = "" }
    onLangChanged: picked = ""

    Row {
        width: parent.width
        spacing: 12
        Rectangle {
            width: 34; height: 34; radius: sheet.c.square ? 0 : 9
            color: sheet.c.mono ? sheet.c.bg : Paint.alpha("#22C55E", 0.16)
            border.width: sheet.c.mono ? 1 : 0; border.color: sheet.c.text
            Text { anchors.centerIn: parent; text: "⌨"; color: sheet.c.text; font.pixelSize: Theme.fs(17) }
        }
        Column {
            width: parent.width - 46
            spacing: 2
            Text { text: qsTr("Add a way to type"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Each one works on this computer. Pick one now; add others any time.")
                   color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
        }
    }
    Segmented {
        itemHeight: 28; fontSize: 12.5
        options: sheet.langs
        current: sheet.lang
        onPicked: (v) => sheet.lang = v
    }
    Grid {
        width: parent.width
        columns: 2
        spacing: 10
        Repeater {
            model: sheet.shown
            delegate: Rectangle {
                id: way
                required property var modelData
                readonly property bool on: sheet.picked === modelData.id
                width: (parent.width - 10) / 2
                height: wayCol.implicitHeight + 24
                radius: sheet.c.itemRadius
                color: on ? (sheet.c.mono ? sheet.c.bg : Paint.alpha(sheet.c.accent, 0.07)) : (sheet.c.mono ? sheet.c.bg : sheet.c.card)
                border.width: on ? 2 : 1
                border.color: on ? (sheet.c.mono ? sheet.c.text : sheet.c.accent) : sheet.c.cardBorder
                opacity: modelData.added ? 0.55 : 1
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.name + ", " + modelData.about
                Accessible.checked: on
                MouseArea { anchors.fill: parent; enabled: !way.modelData.added; cursorShape: Qt.PointingHandCursor; onClicked: sheet.picked = way.modelData.id }
                Column {
                    id: wayCol
                    x: 12; y: 12
                    width: parent.width - 24
                    spacing: 7
                    Item {
                        width: parent.width; height: 20
                        Row {
                            spacing: 8
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 14; height: 14; radius: 7
                                color: "transparent"; border.width: way.on ? 4 : 1.5
                                border.color: way.on ? (sheet.c.mono ? sheet.c.text : sheet.c.accent) : sheet.c.muted
                            }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: way.modelData.name; color: sheet.c.text
                                   font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Repeater {
                                model: [way.modelData.id === "pinyin" ? qsTr("Recommended") : "", way.modelData.script || ""].filter((x) => x !== "")
                                delegate: Rectangle {
                                    required property string modelData
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: tagText.implicitWidth + 12; height: 18; radius: sheet.c.square ? 0 : 9
                                    color: sheet.c.mono ? sheet.c.bg : Paint.alpha(modelData === qsTr("Recommended") ? "#22C55E" : sheet.c.accent, 0.14)
                                    border.width: sheet.c.mono ? 1 : 0; border.color: sheet.c.text
                                    Text { id: tagText; anchors.centerIn: parent; text: parent.modelData; color: sheet.c.text
                                           font.family: sheet.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold }
                                }
                            }
                        }
                        // Where it is: added already (then nothing else), its download size, or in Zirah
                        Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                               text: way.modelData.added ? "✓ " + qsTr("Added")
                                   : way.modelData.addon === "" ? qsTr("In Zirah")
                                   : way.modelData.installed ? qsTr("On this computer") : way.modelData.size
                               color: way.modelData.added ? sheet.c.text : sheet.c.muted
                               font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: way.modelData.added ? Font.DemiBold : Font.Normal }
                    }
                    Rectangle {
                        width: parent.width; height: 34; radius: sheet.c.square ? 0 : 6
                        color: sheet.c.mono ? sheet.c.bg : sheet.c.fieldBg
                        border.width: 1; border.color: sheet.c.mono ? sheet.c.text : sheet.c.cardBorder
                        Text { x: 10; anchors.verticalCenter: parent.verticalCenter; text: way.modelData.sample; color: sheet.c.text
                               font.family: sheet.t.font; font.pixelSize: Theme.fs(14) }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: way.modelData.about; color: sheet.c.muted
                           font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
        }
    }
    // Where it comes from, and the fonts
    Rectangle {
        width: parent.width
        height: noteText.implicitHeight + 20
        radius: sheet.c.itemRadius
        color: sheet.c.mono ? sheet.c.bg : Paint.alpha("#22C55E", 0.1)
        border.width: sheet.c.mono ? 1 : 0; border.color: sheet.c.text
        Text {
            id: noteText
            x: 12; y: 10; width: parent.width - 24; wrapMode: Text.Wrap
            textFormat: Text.StyledText
            text: {
                // The one picked, else the tab's first (Japanese: Mozc, an add-on)
                const o = sheet.choice || (sheet.shown.length ? sheet.shown[0] : null)
                let s = o && o.addon !== "" && !o.installed
                        ? qsTr("<b>Comes as a signed add-on</b> for everyone on this computer, so it asks an administrator’s password once.")
                        : o && o.addon !== "" ? qsTr("<b>On this computer already</b> (a signed add-on). It types here.")
                        : qsTr("<b>Already in Zirah.</b> It types on this computer.")
                if (!TypingSettings.fonts) s += " " + qsTr("The fonts for Chinese, Japanese and Korean (55 MB) follow in the background; until they’re here, the letters may show as boxes.")
                // Chinese: the one way that would send what you type away is left out
                if (sheet.lang === "zh") s += " " + qsTr("<b>Cloud pinyin</b>, which sends what you type to a web service for better guesses, is never included.")
                else s += " " + qsTr("Nothing you type is sent anywhere.")
                return s
            }
            color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
    Item {
        width: parent.width; height: 34
        Text {
            anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - buttons.width - 12; elide: Text.ElideRight
            text: sheet.choice ? qsTr("Then Ctrl+Space switches to it.") : ""
            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Row {
            id: buttons
            anchors.right: parent.right
            spacing: 8
            PushButton { text: qsTr("Cancel"); onClicked: sheet.close() }
            PushButton {
                primary: true
                enabled: sheet.choice !== null && TypingSettings.busy === ""
                text: sheet.choice ? qsTr("Add %1").arg(sheet.choice.name) : qsTr("Add")
                onClicked: { TypingSettings.add(sheet.picked); sheet.close() }
            }
        }
    }
}
