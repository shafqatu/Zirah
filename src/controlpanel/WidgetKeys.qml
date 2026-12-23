import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// A widget's keys (the canvas board WidgetKeys, step "Seeing and changing a
// key"; src/widgets/CONTRACT.md, "Keys for widgets"): for each site, whether
// it has the person's key, its use in the last seven days, Change… (the
// widget host's own key card) and Remove key. The key itself is never here:
// only how it's sent, when it was added and its last four characters.
Column {
    id: keys
    property string widget: ""
    property bool own: widget.startsWith("own/")
    property var host
    spacing: 12
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var list: WidgetSettings.keys[widget] || []
    visible: list.length > 0
    onWidgetChanged: if (widget !== "") WidgetSettings.loadKeys(widget)
    Component.onCompleted: if (widget !== "") WidgetSettings.loadKeys(widget)

    function tell(why) { if (why && keys.host) keys.host.toast(why) }
    function howWords(k) {
        return k.how === "bearer" ? "Authorization: Bearer" : k.how === "query" ? "?\u2060" + k.name : k.name
    }
    function since(day) {
        if (!day) return ""
        const d = new Date(day + "T00:00:00"), today = new Date()
        today.setHours(0, 0, 0, 0)
        const n = Math.round((today - d) / 86400000)
        return n <= 0 ? qsTr("added today") : n === 1 ? qsTr("added yesterday") : qsTr("added %1").arg(d.toLocaleDateString(Qt.locale(), Locale.ShortFormat))
    }
    function lastWords(stamp) {
        if (!stamp) return qsTr("Not used yet")
        const m = Math.max(0, Math.round((Date.now() - new Date(stamp).getTime()) / 60000))
        return m < 1 ? qsTr("Last one just now") : m < 60 ? qsTr("Last one %n minute(s) ago", "", m)
             : m < 1440 ? qsTr("Last one %n hour(s) ago", "", Math.round(m / 60)) : qsTr("Last one %n day(s) ago", "", Math.round(m / 1440))
    }

    Text {
        visible: keys.own
        width: parent.width
        text: qsTr("Keys this widget asks for") + ": " + keys.list.map(k => k.host + " " + (k.how === "bearer" ? qsTr("as Bearer") : k.how === "query" ? "?\u2060" + k.name : k.name)).join(" · ")
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: keys.c.muted
        font.family: keys.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
    }

    Repeater {
        model: keys.list
        delegate: Card {
            id: card
            required property var modelData
            readonly property var k: modelData
            readonly property int most: Math.max(1, ...(k.days || [0]))
            width: keys.width
            padding: 16
            spacing: 12

            Row {
                width: parent.width
                spacing: 12
                NetIconBox {
                    width: 36
                    hue: "#B45309"
                    path: "M7.5 10a5.5 5.5 0 1 0 0 11a5.5 5.5 0 1 0 0-11z M11.4 14.6L21 5 M18 8l2.5 2.5 M15.5 10.5l2 2"
                }
                Column {
                    width: parent.width - 48 - pill.width - 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text {
                        width: parent.width
                        text: qsTr("Key for %1").arg("\u2066" + card.k.host + "\u2069")
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: keys.c.text
                        font.family: keys.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width
                        text: card.k.set ? qsTr("Sent as “%1” · %2").arg("\u2066" + keys.howWords(card.k) + "\u2069").arg(keys.since(card.k.since))
                                         : qsTr("No key yet: the widget shows “Needs your key”.")
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: keys.c.muted
                        font.family: keys.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    // Its last four characters only (the board: "•••• 7f3a"), to tell two keys apart
                    Text {
                        visible: card.k.set && /^[\x21-\x7e]{4}$/.test(card.k.ending || "")
                        text: "\u2066\u2022\u2022\u2022\u2022 " + (card.k.ending || "") + "\u2069"
                        textFormat: Text.PlainText
                        color: keys.c.text
                        font.family: keys.t.monoFont; font.pixelSize: Theme.fs(13); font.letterSpacing: 1
                    }
                }
                NetPill {
                    id: pill
                    anchors.verticalCenter: parent.verticalCenter
                    text: card.k.state === "ok" ? qsTr("In use") : card.k.state === "refused" ? qsTr("Refused") : qsTr("Needs a key")
                    tone: card.k.state === "ok" ? "ok" : card.k.state === "refused" ? "bad" : "warn"
                }
            }

            // Its use, the last seven days
            Item {
                visible: card.k.set
                width: parent.width
                height: 96
                Column {
                    id: figure
                    width: 150
                    spacing: 2
                    Text {
                        text: Number(card.k.week || 0).toLocaleString(Qt.locale(), "f", 0)
                        color: keys.c.text
                        font.family: keys.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width
                        text: qsTr("requests with the key this week")
                        wrapMode: Text.Wrap
                        color: keys.c.muted
                        font.family: keys.t.font; font.pixelSize: Theme.fs(11)
                    }
                    Text {
                        width: parent.width
                        text: keys.lastWords(card.k.last)
                        wrapMode: Text.Wrap
                        color: keys.c.muted
                        font.family: keys.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Item {
                    anchors.left: figure.right; anchors.leftMargin: 16
                    anchors.right: parent.right
                    height: parent.height
                    Accessible.role: Accessible.Chart
                    Accessible.name: qsTr("Uses of the key in the last seven days") + ": " + (card.k.days || []).join(", ")
                    Row {
                        id: bars
                        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
                        width: parent.width
                        height: parent.height - 30
                        spacing: 6
                        Repeater {
                            model: card.k.days || []
                            delegate: Item {
                                required property var modelData
                                required property int index
                                width: (bars.width - 6 * 6) / 7
                                height: bars.height
                                Rectangle {
                                    anchors.bottom: parent.bottom
                                    width: parent.width
                                    height: Math.max(2, parent.height * modelData / card.most)
                                    radius: keys.c.square ? 0 : 3
                                    color: keys.c.mono ? keys.c.text : index === 6 ? keys.c.accent : Paint.alpha(keys.c.accent, 0.45)
                                }
                                Text {
                                    anchors.top: parent.bottom; anchors.topMargin: 3
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: { const d = new Date(); d.setDate(d.getDate() - (6 - index)); return d.toLocaleDateString(Qt.locale(), "ddd").substring(0, 2) }
                                    color: keys.c.muted
                                    font.family: keys.t.font; font.pixelSize: Theme.fs(9.5)
                                }
                            }
                        }
                    }
                    Text {
                        anchors.top: parent.top
                        text: qsTr("Uses of the key in the last seven days")
                        color: keys.c.muted
                        font.family: keys.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }

            // Where it goes, and what happens when it's refused
            Column {
                width: parent.width
                spacing: 6
                Repeater {
                    model: [
                        { d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3.5 12h17", k: qsTr("Goes", "where a widget's key is sent"),
                          v: qsTr("Only to %1, through its courier").arg("\u2066" + card.k.host + "\u2069") },
                        { d: "M12 8v5 M12 16.5h.01 M10.3 3.9L2 18a2 2 0 0 0 1.7 3h16.6a2 2 0 0 0 1.7-3L13.7 3.9a2 2 0 0 0-3.4 0z",
                          k: qsTr("If the site refuses the key"), v: qsTr("The widget shows “Needs your key” and you’re asked again") }
                    ]
                    delegate: Row {
                        required property var modelData
                        width: parent.width
                        spacing: 10
                        PathIcon { y: 2; size: 15; path: modelData.d; color: keys.c.mono ? keys.c.text : keys.c.accent }
                        Column {
                            width: parent.width - 25
                            Text { width: parent.width; text: modelData.k; wrapMode: Text.Wrap; color: keys.c.muted; font.family: keys.t.font; font.pixelSize: Theme.fs(11) }
                            Text { width: parent.width; text: modelData.v; wrapMode: Text.Wrap; color: keys.c.text; font.family: keys.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        }
                    }
                }
            }

            Flow {
                width: parent.width
                spacing: 8
                PushButton {
                    primary: !card.k.set || card.k.state !== "ok"
                    text: card.k.set ? qsTr("Change…") : qsTr("Add key…")
                    enabled: WidgetSettings.hostRunning
                    onClicked: keys.tell(WidgetSettings.askKey(keys.widget, card.k.host))
                }
                PushButton {
                    visible: card.k.set
                    danger: true
                    text: qsTr("Remove key")
                    enabled: WidgetSettings.hostRunning
                    onClicked: keys.host.confirm.ask(qsTr("Remove the key for %1?").arg(card.k.host),
                                                     qsTr("It goes from your keyring. The widget then shows “Needs your key” until you give it one again."),
                                                     qsTr("Remove key"), () => keys.tell(WidgetSettings.removeKey(keys.widget, card.k.host)))
                }
            }

            Text {
                width: parent.width
                text: keys.own ? qsTr("Your own key, in your keyring. The pictures below use it through the courier, like the widget on the desktop.")
                                 + " " + qsTr("The file leaves your key out. Whoever adds it is asked for their own.")
                               : qsTr("A key is never shown again, here or anywhere: Change… asks for a new one. Removing the widget removes its key.")
                wrapMode: Text.Wrap
                color: keys.c.muted
                font.family: keys.t.font; font.pixelSize: Theme.fs(11)
                lineHeight: 1.2
            }
        }
    }
}
