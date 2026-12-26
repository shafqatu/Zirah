import QtQuick
import Zirah.Ui
import Zirah.Dictionary

// Dictionary's settings: looking online (Wiktionary, on unless switched
// off, and exactly what is sent), speech (an add-on), languages (FreeDict
// add-ons, both ways with English where FreeDict has both), recent words,
// and where the words come from.
Item {
    id: sheet
    visible: false
    readonly property var t: Theme.t
    function open() { visible = true; Dictionary.refreshAddons(); forceActiveFocus() }
    function close() { visible = false }
    Keys.onEscapePressed: close()

    function mb(bytes) { return bytes > 0 ? qsTr("%1 MB").arg((bytes / 1e6).toFixed(bytes < 1e7 ? 1 : 0)) : "" }

    component Small: Text { color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap; lineHeight: 1.15 }
    component Head: Text { color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
    component Section: Rectangle {
        default property alias content: inner.data
        property string icon
        property string title
        width: parent ? parent.width : 0
        height: inner.implicitHeight + 64
        radius: Look.ir
        color: Look.card
        border.width: 1; border.color: Look.cardBorder
        Row {
            x: 14; y: 14
            spacing: 8
            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[parent.parent.icon] || ""; size: 15; lineWidth: 2.1; color: Theme.c.text }
            Head { text: parent.parent.title }
        }
        Column { id: inner; x: 14; y: 44; width: parent.width - 28; spacing: 8 }
    }

    Rectangle { anchors.fill: parent; color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : (Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)); MouseArea { anchors.fill: parent; onClicked: sheet.close() } }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(700, parent.width - 60)
        height: Math.min(parent.height - 40, body.implicitHeight + 36)
        MouseArea { anchors.fill: parent }
        Flickable {
            id: flick
            anchors.fill: parent
            contentHeight: body.implicitHeight + 36
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: body
                x: 20; y: 18; width: flick.width - 40
                spacing: 12
                Item {
                    width: parent.width; height: 40
                    Row {
                        spacing: 12
                        FxIcon { iconId: "dictionary"; size: 40 }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Dictionary settings"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                    }
                    IconBtn { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; primary: true; text: qsTr("Done"); tip: qsTr("Done") + " (Esc)"; onClicked: sheet.close() }
                }

                Section {
                    icon: "globe"; title: qsTr("Looking online")
                    Item {
                        width: parent.width; height: Math.max(onlineCol.implicitHeight, 26)
                        Column {
                            id: onlineCol
                            width: parent.width - 70
                            spacing: 3
                            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Ask Wiktionary about words that aren’t here"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
                            Small { width: parent.width; text: qsTr("Only the word is sent, to en.wiktionary.org, by Dictionary’s walled-off online part; nothing about you, and no list of what you looked up. Everything else is answered on this computer.") }
                        }
                        FSwitch { anchors.right: parent.right; y: 2; checked: Dictionary.online; onToggled: (on) => Dictionary.online = on }
                    }
                }

                Section {
                    icon: "speaker"; title: qsTr("Speech")
                    Small {
                        width: parent.width
                        text: Dictionary.speech ? qsTr("eSpeak NG is here: speakers say words, and how a word is said is written in IPA.")
                              : Dictionary.speechState === "getting" ? qsTr("Getting eSpeak NG… %1%").arg(Dictionary.speechProgress)
                              : Dictionary.addonsHere ? qsTr("Saying words needs eSpeak NG, an add-on of about 11 MB. It’s fetched the first time you press a speaker, or now.")
                              : qsTr("Saying words needs eSpeak NG, an add-on. Add-ons come on an installed Zirah; this one can’t fetch them.")
                    }
                    IconBtn {
                        visible: !Dictionary.speech && Dictionary.addonsHere && Dictionary.speechState !== "getting"
                        icon: "speaker"; text: qsTr("Get speech")
                        onClicked: Dictionary.getSpeech()
                    }
                }

                Section {
                    icon: "language"; title: qsTr("Languages")
                    Small {
                        width: parent.width
                        text: qsTr("Dictionaries between English and other languages, from FreeDict, each an add-on (an administrator’s password). A language you get shows in the list under the search.")
                              + (Dictionary.addonsHere ? "" : " " + qsTr("This Zirah can’t fetch add-ons; an installed one can."))
                    }
                    Grid {
                        width: parent.width
                        columns: width > 520 ? 2 : 1
                        columnSpacing: 10; rowSpacing: 4
                        Repeater {
                            model: Dictionary.languageAddons
                            delegate: Rectangle {
                                id: lang
                                required property var modelData
                                width: (parent.width - (parent.columns - 1) * 10) / parent.columns
                                height: 40
                                radius: Look.rowR
                                color: modelData.state === "on" ? Look.accentSoft : "transparent"
                                Column {
                                    x: 8; anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - action.width - 24
                                    spacing: 1
                                    Text { text: lang.modelData.shown; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                    Text {
                                        width: parent.width; elide: Text.ElideRight
                                        text: lang.modelData.pairs + (lang.modelData.size > 0 && lang.modelData.state === "none" ? " · " + sheet.mb(lang.modelData.size) : "")
                                              + (lang.modelData.state === "restart" ? " · " + qsTr("after a restart") : lang.modelData.state === "removing" ? " · " + qsTr("goes at the restart") : "")
                                        color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                                    }
                                }
                                IconBtn {
                                    id: action
                                    anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                                    visible: Dictionary.addonsHere && lang.modelData.state !== "restart" && lang.modelData.state !== "removing"
                                    enabled: lang.modelData.state !== "getting"
                                    icon: lang.modelData.state === "on" ? "trash" : (lang.modelData.state === "getting" ? "" : "plus")
                                    text: lang.modelData.state === "on" ? "" : lang.modelData.state === "getting" ? (lang.modelData.progress > 0 ? lang.modelData.progress + "%" : qsTr("Getting…"))
                                          : lang.modelData.state === "failed" ? qsTr("Try again") : qsTr("Get")
                                    tip: lang.modelData.state === "on" ? qsTr("Remove %1").arg(lang.modelData.language) : text
                                    onClicked: lang.modelData.state === "on" ? Dictionary.removeLanguage(lang.modelData.name) : Dictionary.getLanguage(lang.modelData.name)
                                }
                            }
                        }
                    }
                }

                Section {
                    icon: "clock"; title: qsTr("Recent words")
                    Item {
                        width: parent.width; height: 30
                        Small {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 110
                            text: Dictionary.recent.length ? qsTr("The last %1 words you looked up are kept on this computer, for the sidebar.").arg(Dictionary.recent.length)
                                                           : qsTr("None kept. Words you look up show in the sidebar, kept on this computer only.")
                        }
                        IconBtn { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; icon: "trash"; text: qsTr("Clear"); enabled: Dictionary.recent.length > 0; onClicked: Dictionary.clearRecent() }
                    }
                }

                Section {
                    icon: "book"; title: qsTr("Where the words come from")
                    Repeater {
                        model: [{ a: qsTr("WordNet 3.0"), b: qsTr("Princeton University: meanings, examples, similar words, opposites, word families. WordNet licence.") },
                                { a: qsTr("GCIDE"), b: qsTr("Webster’s Revised Unabridged Dictionary (1913) with additions, from the GNU project: older meanings, syllables, origins. GPL 2 or later.") },
                                { a: qsTr("Wiktionary and OPED"), b: qsTr("Urdu, Pashto and English: Wiktionary’s Urdu and Pashto words (CC BY-SA 4.0) and the Austrian Academy of Sciences’ Open Pashto–English Dictionary (CC BY 4.0). Urdu–Pashto is matched by Zirah through English.") },
                                { a: qsTr("FreeDict"), b: qsTr("The language add-ons; each dictionary’s own licence (GPL or CC BY-SA) comes with it.") },
                                { a: qsTr("Wiktionary"), b: qsTr("Online, for words not found here. CC BY-SA 4.0.") },
                                { a: qsTr("eSpeak NG"), b: qsTr("Speech and IPA, in the speech add-on. GPL 3.") }]
                        delegate: Text {
                            required property var modelData
                            width: parent.width
                            wrapMode: Text.Wrap
                            textFormat: Text.StyledText
                            text: "<b>" + modelData.a + "</b>  <font color=\"" + Theme.c.muted + "\">" + modelData.b + "</font>"
                            color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
                        }
                    }
                    Small { width: parent.width; text: qsTr("Their licences are in /usr/share/zirah/dictionary/licences (Urdu and Pashto: /usr/share/doc/zirah-dictionary-ur-ps/copyright).") }
                }
            }
        }
    }
}
