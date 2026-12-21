import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Users › your fingers (canvas board "Fingerprints", steps
// Users, Add a finger, Name & remove): a picture of your hands marks the
// fingers that are set up, each with a name; four pictured places each have a
// switch; this week in a small chart. Adding, removing and turning a place on
// ask your password on the shell's card, never a finger. Shown only on a
// computer with a reader Zirah can use.
Column {
    id: fc
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#A855F7"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var st: Fingers.status
    readonly property var reader: st.reader || ({})
    readonly property var fingers: st.fingers || []
    readonly property var places: st.places || ({})
    readonly property var now: st.now || ({})
    readonly property bool strict: st.level === "strict"
    readonly property color accent: c.mono ? "#000000" : t.dark ? "#A78BFA" : "#9333EA"
    readonly property string fp24: "M12 10.8v4.2 M9.2 9.6a2.9 2.9 0 0 1 5.6 0v6.2 M14.8 18.6a6.6 6.6 0 0 1-.7 1.7 M6.6 15.2V9.8a5.4 5.4 0 0 1 10.8 0v2.4 M9.2 13.4v2.8a5 5 0 0 0 1.4 3.4 M4 12.4V9.8a8 8 0 0 1 16 0v3 M5.8 4.6a10.2 10.2 0 0 1 12.4 0"
    property string editing: ""          // the finger being renamed
    property string removing: ""         // the finger asked about ("*" = all)
    visible: Fingers.service && st.on !== false && reader.present === true
    width: parent ? parent.width : 600

    function dayText(secs) {
        if (!secs) return ""
        const d = new Date(secs * 1000), today = new Date()
        const days = Math.round((new Date(today.toDateString()) - new Date(d.toDateString())) / 86400000)
        if (days === 0) return qsTr("Today, %1").arg(Qt.formatTime(d, "hh:mm"))
        if (days === 1) return qsTr("Yesterday")
        if (days < 7) return Qt.formatDate(d, "dddd")
        return Qt.formatDate(d, "d MMM")
    }
    // Why the password comes first now, in a line (or "")
    readonly property string waitLine: ({
        "restart": qsTr("After a restart your password comes first; then your finger works again."),
        "hours": qsTr("It’s been 48 hours without your password: type it once, then your finger works again."),
        "misses": qsTr("Fingers rest after 5 misses in a row, until you type your password."),
        "reader": qsTr("A different reader: your fingers wait for your password."),
        "fingers-changed": qsTr("Your fingers changed: your password comes first once, then a finger works again."),
        "password-changed": qsTr("Your password changed: type it once, then a finger works again."),
        "level": qsTr("The security level changed: your password comes first once."),
        "lid": qsTr("The lid is closed: the reader is under it."),
        "travel": qsTr("You’re travelling: only your password opens this computer. Control Panel › Travel has the switch."),
        "remote": qsTr("Someone is connected from another computer: fingers wait until they leave.")
    })[now.lock || ""] || ""

    // ---- the hero: your hands and your fingers ----
    PageHero {
        width: parent.width
        hue: fc.hueColor
        padding: 18
        Row {
            width: parent.width
            spacing: 22
            Column {
                spacing: 6
                Text { text: qsTr("FINGERPRINTS"); color: fc.hue.ink; font.family: fc.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                FingerHands {
                    width: 270; height: 150
                    states: {
                        const s = {}
                        for (const f of fc.fingers) s[f.finger] = (fc.removing === f.finger || fc.removing === "*") ? "rm" : "have"
                        return s
                    }
                }
                Text { text: qsTr("Marked: the fingers that are set up"); color: fc.c.muted; font.family: fc.t.font; font.pixelSize: Theme.fs(11) }
            }
            Column {
                width: parent.width - 270 - 22
                spacing: 8
                Row {
                    spacing: 8
                    Text { id: countText; text: fc.fingers.length === 1 ? qsTr("1 finger") : qsTr("%1 fingers").arg(fc.fingers.length)
                           color: fc.c.text; font.family: fc.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                    Text { anchors.baseline: countText.baseline; text: qsTr("set up · up to %1").arg(fc.st.max || 5); color: fc.c.muted; font.family: fc.t.font; font.pixelSize: Theme.fs(12) }
                }
                Row {
                    spacing: 6
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: fc.fp24; color: fc.hue.ink }
                    Text {
                        text: (fc.reader.name || qsTr("Fingerprint reader")) + " · " + (fc.reader.onChip ? qsTr("matches on its own chip") : qsTr("matched by this computer"))
                        color: fc.c.muted; font.family: fc.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Text {
                    visible: fc.waitLine !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: fc.waitLine
                    color: fc.c.mono ? fc.c.text : fc.c.warn; font.family: fc.t.font; font.pixelSize: Theme.fs(11.5)
                }
                // One row per finger: its name, which finger, when it was added
                Repeater {
                    model: fc.fingers
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        readonly property bool askingRemove: fc.removing === modelData.finger
                        readonly property bool renaming: fc.editing === modelData.finger
                        width: parent.width
                        height: askingRemove ? 56 : 42
                        radius: fc.c.square ? 0 : 9
                        color: askingRemove ? (fc.c.mono ? "#FFFFFF" : Paint.alpha(fc.c.bad, 0.10)) : (fc.c.mono ? "#FFFFFF" : fc.t.dark ? Qt.rgba(0, 0, 0, 0.18) : Qt.rgba(1, 1, 1, 0.78))
                        border.width: askingRemove || renaming ? (fc.c.mono ? 2 : 1) : 1
                        border.color: askingRemove ? (fc.c.mono ? "#000000" : fc.c.bad) : renaming ? fc.hue.line : fc.c.cardBorder
                        Rectangle {
                            x: 10; anchors.verticalCenter: parent.verticalCenter
                            width: 26; height: 26; radius: fc.c.square ? 0 : 13
                            color: fc.c.mono ? "#FFFFFF" : fc.hue.soft
                            border.width: fc.c.mono ? 1 : 0; border.color: "#000000"
                            PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; path: fc.fp24; color: fc.hue.ink }
                        }
                        Column {
                            x: 46; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 46 - actions.width - 16
                            visible: !row.renaming
                            Text { width: parent.width; elide: Text.ElideRight
                                   text: row.askingRemove ? qsTr("Remove “%1”?").arg(row.modelData.name || Fingers.fingerLabel(row.modelData.finger))
                                                          : (row.modelData.name || Fingers.fingerLabel(row.modelData.finger))
                                   color: row.askingRemove ? fc.c.bad : fc.c.text; font.family: fc.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2
                                   text: row.askingRemove ? (fc.reader.onChip ? qsTr("Its print leaves the reader’s chip. Asks your password, never a finger.")
                                                                              : qsTr("Its print leaves this computer. Asks your password, never a finger."))
                                                          : Fingers.fingerLabel(row.modelData.finger)
                                   color: fc.c.muted; font.family: fc.t.font; font.pixelSize: Theme.fs(11) }
                        }
                        // Renaming in place: names are only for you
                        Field {
                            id: nameField
                            visible: row.renaming
                            x: 46; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 46 - actions.width - 16
                            name: qsTr("Name")
                            onVisibleChanged: if (visible) { text = row.modelData.name || ""; input.forceActiveFocus(); input.selectAll() }
                            onAccepted: { Fingers.rename(row.modelData.finger, text); fc.editing = "" }
                            Keys.onEscapePressed: fc.editing = ""
                        }
                        Row {
                            id: actions
                            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                            spacing: 12
                            Text { visible: !row.askingRemove && !row.renaming; anchors.verticalCenter: parent.verticalCenter
                                   text: fc.dayText(row.modelData.added) !== "" ? qsTr("Added %1").arg(fc.dayText(row.modelData.added)) : ""
                                   color: fc.c.muted; font.family: fc.t.font; font.pixelSize: Theme.fs(11) }
                            LinkText { visible: !row.askingRemove && !row.renaming; text: qsTr("Rename"); onClicked: { fc.removing = ""; fc.editing = row.modelData.finger } }
                            LinkText { visible: !row.askingRemove && !row.renaming; danger: true; text: qsTr("Remove…"); onClicked: { fc.editing = ""; fc.removing = row.modelData.finger } }
                            LinkText { visible: row.renaming; text: qsTr("Done"); onClicked: { Fingers.rename(row.modelData.finger, nameField.text); fc.editing = "" } }
                            PushButton { visible: row.askingRemove; fontSize: 12; text: qsTr("Cancel"); onClicked: fc.removing = "" }
                            PushButton { visible: row.askingRemove; fontSize: 12; danger: true; text: qsTr("Remove…"); enabled: !Fingers.busy
                                         onClicked: Fingers.remove(row.modelData.finger) }
                        }
                    }
                }
                Text {
                    visible: fc.fingers.length === 0
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("No fingers yet. Add one to unlock the screen, log in again and answer questions with a touch.")
                    color: fc.c.muted; font.family: fc.t.font; font.pixelSize: Theme.fs(12)
                }
                Item {
                    width: parent.width; height: 34
                    PushButton {
                        primary: true; fontSize: 12.5
                        text: qsTr("Add a finger…")
                        enabled: fc.fingers.length < (fc.st.max || 5) && !Fingers.busy
                        onClicked: { fc.editing = ""; fc.removing = ""; Fingers.resetEnroll(); addSheet.open() }
                    }
                    // Removing all of them asks once
                    Row {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        visible: fc.fingers.length > 0
                        Text { visible: fc.removing === "*"; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Remove every finger?")
                               color: fc.c.bad; font.family: fc.t.font; font.pixelSize: Theme.fs(12) }
                        PushButton { visible: fc.removing === "*"; fontSize: 12; text: qsTr("Cancel"); onClicked: fc.removing = "" }
                        PushButton { visible: fc.removing === "*"; fontSize: 12; danger: true; text: qsTr("Remove All…"); enabled: !Fingers.busy; onClicked: Fingers.remove("") }
                        LinkText { visible: fc.removing !== "*"; danger: true; text: qsTr("Remove all fingers…"); onClicked: { fc.editing = ""; fc.removing = "*" } }
                    }
                }
                Text {
                    visible: Fingers.error !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: Fingers.error
                    color: fc.c.bad; font.family: fc.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
    }

    // ---- where your finger works ----
    Column {
        width: parent.width
        spacing: 8
        Row {
            spacing: 10
            Text { id: whereTitle; text: qsTr("Where your finger works"); color: fc.c.text; font.family: fc.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                   Accessible.role: Accessible.Heading; Accessible.name: text }
            Text { anchors.baseline: whereTitle.baseline
                   text: fc.strict ? qsTr("Strict level · only the lock screen") : qsTr("Standard level · at Strict, only the lock screen")
                   color: fc.c.muted; font.family: fc.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Row {
            id: placeRow
            width: parent.width
            spacing: 10
            readonly property real tile: (width - 30) / 4
            Repeater {
                model: [
                    { key: "lock", title: qsTr("Lock screen"), note: qsTr("Not after a restart, 48 hours or 5 misses."), kind: "steel" },
                    { key: "login", title: qsTr("Logging in"), note: qsTr("Not the first login after a start."), kind: "chips" },
                    { key: "admin", title: qsTr("Administrator"), note: qsTr("The shell’s card: apps, Control Panel, run0."), kind: "card" },
                    { key: "passwords", title: qsTr("Passwords"), note: qsTr("Show, copy and fill, here and in Firefox."), kind: "key" }
                ]
                delegate: Card {
                    id: placeCard
                    required property var modelData
                    readonly property bool on: fc.places[modelData.key] !== false
                    readonly property bool strictOff: fc.strict && modelData.key !== "lock"
                    width: placeRow.tile
                    padding: 10
                    spacing: 8
                    // A small picture of the place
                    Rectangle {
                        width: parent.width; height: 58
                        radius: fc.c.square ? 0 : 7
                        clip: true
                        color: placeCard.modelData.kind === "steel" || placeCard.modelData.kind === "chips" ? "#17181C" : (fc.c.mono ? "#FFFFFF" : fc.hue.wash)
                        border.width: fc.c.mono ? 1 : 0; border.color: "#000000"
                        opacity: placeCard.on && !placeCard.strictOff ? 1 : 0.55
                        // the steel screens: the time, the ring and a badge
                        Column {
                            visible: placeCard.modelData.kind === "steel" || placeCard.modelData.kind === "chips"
                            anchors.centerIn: parent
                            spacing: 3
                            Row {
                                visible: placeCard.modelData.kind === "chips"
                                anchors.horizontalCenter: parent.horizontalCenter
                                spacing: 3
                                Repeater { model: 2
                                    delegate: Rectangle { required property int index; width: 22; height: 6; radius: 3; color: index === 0 ? Qt.rgba(221 / 255, 174 / 255, 72 / 255, 0.4) : Qt.rgba(1, 1, 1, 0.12)
                                                          border.width: 1; border.color: index === 0 ? "#DDAE48" : Qt.rgba(1, 1, 1, 0.2) } }
                            }
                            Text { visible: placeCard.modelData.kind === "steel"; anchors.horizontalCenter: parent.horizontalCenter; text: "09:12"; color: "#F3F4F6"; font.family: fc.t.font; font.pixelSize: 9; font.weight: Font.DemiBold }
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 26; height: 26; radius: 13
                                color: "#2E323A"; border.width: 1.5; border.color: "#DDAE48"
                                Rectangle { x: 16; y: 16; width: 12; height: 12; radius: 6; color: "#DDAE48"
                                    PathIcon { anchors.centerIn: parent; size: 8; lineWidth: 2.4; path: fc.fp24; color: "#2A1C05" } }
                            }
                        }
                        // the cards: an administrator question, Passwords' question
                        Rectangle {
                            visible: placeCard.modelData.kind === "card" || placeCard.modelData.kind === "key"
                            anchors.centerIn: parent
                            width: parent.width - 28; height: 34
                            radius: fc.c.square ? 0 : 6
                            color: fc.c.card; border.width: 1; border.color: fc.c.cardBorder
                            Row {
                                anchors.centerIn: parent
                                spacing: 6
                                Rectangle { width: 20; height: 20; radius: 10; color: fc.c.mono ? "#FFFFFF" : fc.hue.soft; border.width: 1.5; border.color: fc.accent
                                    PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2; path: fc.fp24; color: fc.accent } }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: placeCard.modelData.kind === "card" ? qsTr("Administrator") : qsTr("Show password?")
                                       color: fc.c.text; font.family: fc.t.font; font.pixelSize: 9; font.weight: Font.DemiBold }
                            }
                        }
                    }
                    Item {
                        width: parent.width; height: 24
                        Text { anchors.verticalCenter: parent.verticalCenter; text: placeCard.modelData.title; color: fc.c.text; font.family: fc.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Toggle {
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            name: placeCard.modelData.title
                            checked: placeCard.on && !placeCard.strictOff
                            enabled: !Fingers.busy && !placeCard.strictOff
                            onToggled: (on) => Fingers.setPlace(placeCard.modelData.key, on)
                        }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: placeCard.strictOff ? qsTr("At Strict: the password.") : placeCard.modelData.note
                           color: fc.c.muted; font.family: fc.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
        }
    }

    // ---- this week: how you got in ----
    Card {
        width: parent.width
        padding: 14
        visible: fc.fingers.length > 0
        Item {
            width: parent.width; height: 64
            Column {
                width: 150
                anchors.verticalCenter: parent.verticalCenter
                Text { text: qsTr("This week"); color: fc.c.text; font.family: fc.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("How you got in, on this computer only"); color: fc.c.muted; font.family: fc.t.font; font.pixelSize: Theme.fs(11) }
            }
            readonly property var week: fc.st.week || []
            readonly property int peak: Math.max(4, ...week.map((d) => (d.finger || 0) + (d.password || 0) + (d.missed || 0)))
            readonly property color pwInk: fc.c.mono ? "#000000" : fc.t.dark ? Qt.rgba(1, 1, 1, 0.45) : "#94A3B8"
            readonly property color missInk: fc.c.mono ? "#FFFFFF" : "#F59E0B"
            Row {
                id: bars
                x: 170; anchors.bottom: parent.bottom
                spacing: 14
                Repeater {
                    model: parent.parent.week
                    delegate: Column {
                        required property var modelData
                        readonly property real unit: 40 / parent.parent.peak
                        spacing: 0
                        Item { width: 20; height: 44 - (modelData.finger || 0) * unit - (modelData.password || 0) * unit - (modelData.missed || 0) * unit }
                        Rectangle { width: 20; height: (modelData.missed || 0) * unit; color: parent.parent.parent.missInk; border.width: fc.c.mono && height > 0 ? 1 : 0; border.color: "#000000" }
                        Rectangle { width: 20; height: (modelData.password || 0) * unit; color: parent.parent.parent.pwInk }
                        Rectangle { width: 20; height: (modelData.finger || 0) * unit; color: fc.accent; radius: 0 }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.day || ""; color: fc.c.muted; font.family: fc.t.font; font.pixelSize: Theme.fs(10) }
                    }
                }
            }
            Column {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                readonly property var sums: {
                    let f = 0, p = 0, m = 0
                    for (const d of (fc.st.week || [])) { f += d.finger || 0; p += d.password || 0; m += d.missed || 0 }
                    return [[f, qsTr("with a finger"), fc.accent], [p, qsTr("with your password"), parent.pwInk], [m, qsTr("fingers not recognised"), parent.missInk]]
                }
                Repeater {
                    model: parent.sums
                    delegate: Row {
                        required property var modelData
                        spacing: 6
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: modelData[2]; border.width: fc.c.mono ? 1 : 0; border.color: "#000000" }
                        Text { text: modelData[0]; color: fc.c.text; font.family: fc.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        Text { text: modelData[1]; color: fc.c.muted; font.family: fc.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
        }
    }

    FingerAddSheet { id: addSheet; host: fc.host }
    // Pictures for the docs (ZIRAH_FINGERS_SHEET)
    Component.onCompleted: {
        if (Fingers.sampleSheet === "add") addSheet.openSample()
        else if (Fingers.sampleSheet === "remove" && fc.fingers.length > 1) fc.removing = fc.fingers[1].finger
        else if (Fingers.sampleSheet === "rename" && fc.fingers.length > 0) fc.editing = fc.fingers[fc.fingers.length - 1].finger
    }
    Connections {
        target: Fingers
        function onDone(what, ok) { if (ok && (what === "remove")) fc.removing = "" }
    }

    component LinkText: Text {
        property bool danger: false
        signal clicked()
        color: danger ? fc.c.bad : (fc.c.mono ? fc.c.text : fc.c.accent)
        font.family: fc.t.font; font.pixelSize: Theme.fs(11.5); font.underline: lm.containsMouse || fc.c.mono
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        MouseArea { id: lm; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: parent.clicked() }
        Accessible.role: Accessible.Link
        Accessible.name: text
    }
}
