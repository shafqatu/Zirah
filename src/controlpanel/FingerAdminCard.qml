import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Users, as an administrator (canvas board "Fingerprint rules", step
// Administrator): one switch for the whole computer, how many fingers each
// person has, and recent finger use (30 days; never which finger, never a
// print). An administrator can remove someone's fingers, never add one for
// them: each person adds their own, with their own password.
Column {
    id: ac
    spacing: 12
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: Paint.hue("#A855F7", t, c)
    readonly property color accent: c.mono ? "#000000" : t.dark ? "#A78BFA" : "#9333EA"
    readonly property var st: Fingers.status
    readonly property string fp24: "M12 10.8v4.2 M9.2 9.6a2.9 2.9 0 0 1 5.6 0v6.2 M14.8 18.6a6.6 6.6 0 0 1-.7 1.7 M6.6 15.2V9.8a5.4 5.4 0 0 1 10.8 0v2.4 M9.2 13.4v2.8a5 5 0 0 0 1.4 3.4 M4 12.4V9.8a8 8 0 0 1 16 0v3 M5.8 4.6a10.2 10.2 0 0 1 12.4 0"
    property string asking: ""          // whose fingers are being removed
    // Pictures for the docs (ZIRAH_FINGERS_SHEET=admin): scrolled into view
    Timer {
        interval: 1200
        running: Fingers.sampleSheet === "admin"
        onTriggered: { const w = ac.Window.window; if (w && w.scrollToItem) w.scrollToItem(ac) }
    }
    visible: Fingers.service && st.admin === true && (st.reader || {}).present === true
    width: parent ? parent.width : 600
    readonly property int total: Fingers.people.reduce((n, p) => n + (p.fingers || 0), 0)

    function when(secs) {
        if (!secs) return ""
        const d = new Date(secs * 1000), today = new Date()
        const days = Math.round((new Date(today.toDateString()) - new Date(d.toDateString())) / 86400000)
        if (days === 0) return qsTr("Today %1").arg(Qt.formatTime(d, "hh:mm"))
        if (days < 7) return Qt.formatDate(d, "ddd") + " " + Qt.formatTime(d, "hh:mm")
        return Qt.formatDate(d, "d MMM")
    }
    function howText(e) {
        return ({ finger: qsTr("Finger"), password: qsTr("Password"), misses: qsTr("%1 misses").arg(e.note || 3), rest: qsTr("5 in a row"),
                  paused: qsTr("Paused"), added: qsTr("Added"), removed: qsTr("Removed"), on: qsTr("On"), off: qsTr("Off") })[e.how] || e.how
    }
    function noteText(e) {
        if (e.how === "password") return ({ first: qsTr("First login after the start"), misses: qsTr("After 5 misses"), reader: qsTr("A different reader") })[e.note] || ""
        if (e.how === "misses") return qsTr("Then the password")
        if (e.how === "rest") return qsTr("Fingers rest until the password")
        if (e.how === "paused") return e.note === "gone" ? qsTr("The reader went away") : qsTr("A different reader appeared")
        if (e.how === "removed" && e.note === "admin") return qsTr("By an administrator")
        if (e.how === "removed" && e.note === "all") return qsTr("All of them")
        return ""
    }

    PageHero {
        width: parent.width
        hue: "#A855F7"
        padding: 16
        Row {
            width: parent.width
            spacing: 14
            Rectangle {
                width: 44; height: 44; radius: 22
                color: ac.c.mono ? "#FFFFFF" : ac.hue.soft; border.width: 2; border.color: ac.accent
                PathIcon { anchors.centerIn: parent; size: 24; lineWidth: 2; path: ac.fp24; color: ac.accent }
            }
            Column {
                width: parent.width - 44 - computerSwitch.width - 90 - 3 * 14
                anchors.verticalCenter: parent.verticalCenter
                Text { text: qsTr("FOR THE WHOLE COMPUTER"); color: ac.hue.ink; font.family: ac.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                Text { text: qsTr("Fingerprints on this computer"); color: ac.c.text; font.family: ac.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap
                       text: qsTr("Off stops every finger at once, for everyone; prints stay until removed. Turning it on or off asks an administrator’s password.")
                       color: ac.c.muted; font.family: ac.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            Text { anchors.verticalCenter: parent.verticalCenter; width: 90; horizontalAlignment: Text.AlignRight; wrapMode: Text.Wrap
                   text: qsTr("%1 fingers, %2 people").arg(ac.total).arg(Fingers.people.filter((p) => p.fingers > 0).length)
                   color: ac.c.muted; font.family: ac.t.font; font.pixelSize: Theme.fs(11) }
            Toggle {
                id: computerSwitch
                anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Fingerprints on this computer")
                checked: ac.st.on !== false
                enabled: !Fingers.busy
                onToggled: (on) => Fingers.setComputer(on)
            }
        }
    }

    Card {
        width: parent.width
        Repeater {
            model: Fingers.people
            delegate: Item {
                id: person
                required property var modelData
                required property int index
                width: parent.width; height: 52
                Rectangle { visible: person.index > 0; width: parent.width; height: 1; color: ac.c.divider }
                Rectangle {
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    width: 30; height: 30; radius: 15
                    color: ac.c.mono ? "#000000" : ["#7C3AED", "#0F766E", "#B45309", "#2563EB", "#DB2777"][person.index % 5]
                    Text { anchors.centerIn: parent; text: (person.modelData.fullName || "?").split(" ").filter(w => w).slice(0, 2).map(w => w[0].toUpperCase()).join("")
                           color: "#FFFFFF"; font.family: ac.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                }
                Column {
                    x: 54; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width * 0.3
                    Text { text: person.modelData.fullName + (person.modelData.you ? qsTr(" (you)") : ""); color: ac.c.text; font.family: ac.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; elide: Text.ElideRight; width: parent.width }
                    Text { text: person.modelData.admin ? qsTr("Administrator") : qsTr("Standard"); color: ac.c.muted; font.family: ac.t.font; font.pixelSize: Theme.fs(11) }
                }
                Row {
                    x: parent.width * 0.42; anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Repeater { model: Math.min(5, person.modelData.fingers || 0)
                        delegate: PathIcon { size: 14; lineWidth: 2; path: ac.fp24; color: ac.accent } }
                    Text { text: !person.modelData.fingers ? qsTr("none") : person.modelData.fingers === 1 ? qsTr("1 finger") : qsTr("%1 fingers").arg(person.modelData.fingers)
                           color: ac.c.muted; font.family: ac.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Text {
                    x: parent.width * 0.6; anchors.verticalCenter: parent.verticalCenter
                    text: person.modelData.used ? qsTr("Used %1").arg(ac.when(person.modelData.used)) : (person.modelData.fingers ? "" : qsTr("No fingers set up"))
                    color: ac.c.muted; font.family: ac.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Row {
                    anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Text { visible: person.modelData.you; text: qsTr("Yours: above"); color: ac.c.muted; font.family: ac.t.font; font.pixelSize: Theme.fs(11.5) }
                    Text { visible: !person.modelData.you && !person.modelData.fingers; text: qsTr("Only %1 can add them").arg((person.modelData.fullName || "").split(" ")[0])
                           color: ac.c.muted; font.family: ac.t.font; font.pixelSize: Theme.fs(11.5) }
                    Text {
                        visible: !person.modelData.you && person.modelData.fingers > 0 && ac.asking !== person.modelData.user
                        text: qsTr("Remove %1’s fingers…").arg((person.modelData.fullName || "").split(" ")[0])
                        color: ac.c.bad; font.family: ac.t.font; font.pixelSize: Theme.fs(11.5)
                        MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: ac.asking = person.modelData.user }
                    }
                    PushButton { visible: ac.asking === person.modelData.user; fontSize: 12; text: qsTr("Cancel"); onClicked: ac.asking = "" }
                    PushButton { visible: ac.asking === person.modelData.user; fontSize: 12; danger: true; text: qsTr("Remove…"); enabled: !Fingers.busy
                                 onClicked: { Fingers.removeOf(person.modelData.user); ac.asking = "" } }
                }
            }
        }
    }

    Row {
        width: parent.width
        spacing: 10
        Text { id: logTitle; text: qsTr("Recent finger use"); color: ac.c.text; font.family: ac.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
        Text { anchors.baseline: logTitle.baseline; width: Math.max(0, Math.min(implicitWidth, parent.width - logTitle.width - 10)); elide: Text.ElideRight; text: qsTr("Kept 30 days on this computer. Never which finger, never the print."); color: ac.c.muted; font.family: ac.t.font; font.pixelSize: Theme.fs(11.5) }
    }
    Card {
        width: parent.width
        Text {
            visible: Fingers.log.length === 0
            x: 14; height: 40; verticalAlignment: Text.AlignVCenter
            text: qsTr("Nothing yet."); color: ac.c.muted; font.family: ac.t.font; font.pixelSize: Theme.fs(12)
        }
        Repeater {
            model: Fingers.log.slice(0, 8)
            delegate: Item {
                id: entry
                required property var modelData
                required property int index
                width: parent.width; height: 34
                readonly property string kind: modelData.how === "finger" ? "fp" : modelData.how === "password" ? "pw" : (modelData.how === "added" || modelData.how === "removed" || modelData.how === "on" || modelData.how === "off") ? "pw" : "warn"
                Rectangle { visible: entry.index > 0; width: parent.width; height: 1; color: ac.c.divider }
                Text { x: 14; anchors.verticalCenter: parent.verticalCenter; width: parent.width * 0.16; text: ac.when(entry.modelData.t); color: ac.c.muted; font.family: ac.t.font; font.pixelSize: Theme.fs(11.5) }
                Text { x: parent.width * 0.17; anchors.verticalCenter: parent.verticalCenter; width: parent.width * 0.17; elide: Text.ElideRight; text: entry.modelData.fullName || "—"; color: ac.c.text; font.family: ac.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                Text { x: parent.width * 0.35; anchors.verticalCenter: parent.verticalCenter; text: entry.modelData.where || ""; color: ac.c.text; font.family: ac.t.font; font.pixelSize: Theme.fs(11.5) }
                Rectangle {
                    x: parent.width * 0.58; anchors.verticalCenter: parent.verticalCenter
                    width: howRow.implicitWidth + 16; height: 22; radius: ac.c.square ? 0 : 11
                    color: entry.kind === "fp" ? (ac.c.mono ? "#000000" : ac.hue.soft) : entry.kind === "pw" ? (ac.c.mono ? "#FFFFFF" : Paint.alpha(ac.c.text, 0.07)) : (ac.c.mono ? "#FFFFFF" : Paint.alpha(ac.c.warn, 0.16))
                    border.width: ac.c.mono ? 1 : 0; border.color: "#000000"
                    Row { id: howRow; anchors.centerIn: parent; spacing: 4
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.2
                                   path: entry.kind === "fp" ? ac.fp24 : entry.kind === "pw" ? "M7 11h10v8H7z M9 11V8a3 3 0 0 1 6 0v3" : "M12 4l9 16H3z M12 10v4 M12 17h.01"
                                   color: entry.kind === "fp" ? (ac.c.mono ? "#FFFFFF" : ac.hue.ink) : entry.kind === "pw" ? ac.c.text : (ac.c.mono ? "#000000" : ac.c.warn) }
                        Text { text: ac.howText(entry.modelData); color: entry.kind === "fp" ? (ac.c.mono ? "#FFFFFF" : ac.hue.ink) : entry.kind === "pw" ? ac.c.text : (ac.c.mono ? "#000000" : ac.c.warn)
                               font.family: ac.t.font; font.pixelSize: Theme.fs(11) } }
                }
                Text { x: parent.width * 0.72; anchors.verticalCenter: parent.verticalCenter; width: parent.width * 0.27; elide: Text.ElideRight
                       text: ac.noteText(entry.modelData); color: ac.c.muted; font.family: ac.t.font; font.pixelSize: Theme.fs(11.5) }
            }
        }
    }
}
