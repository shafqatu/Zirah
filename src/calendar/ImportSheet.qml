import QtQuick
import Zirah.Ui
import Zirah.Pim
import Zirah.Calendar

// Adding events from a file, as on the board: what's in it (new, already in
// a calendar, already a holiday), which calendar they go in, and the offer
// to subscribe instead when the file says where it comes from. Only dates,
// times, titles and places are read; nothing in the file runs.
Sheet {
    id: im
    cardWidth: 860
    cardHeight: col.implicitHeight + 36
    property var calendars: []
    property string path: ""
    property string text: ""
    property var preview: ({})
    property string target: ""
    property string error: ""
    signal done(string words)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var writable: calendars.filter(x => !x.readOnly && x.source !== "holidays" && x.source !== "birthdays" && x.source !== "webcal")
    readonly property string fileName: path.split("/").pop()
    readonly property string folder: { const p = path.split("/"); return p.length > 1 ? p[p.length - 2] : "" }
    readonly property string sourceHost: preview.source ? preview.source.replace(/^\w+:\/\//, "").split("/")[0] : ""

    function openFile(p) {
        path = p
        error = ""
        preview = ({})
        text = Pim.readText(p)
        if (!text) { error = qsTr("%1 couldn’t be read.").arg(fileName); open(); return }
        pickTarget()
        ask()
        open()
    }
    function openText(t, name) { path = name || qsTr("events.ics"); text = t; error = ""; pickTarget(); ask(); open() }
    // This computer's calendar first; another when the one picked before is gone
    function pickTarget() {
        if (writable.some(x => x.id === target)) return
        target = writable.length ? (writable.find(x => x.source === "local") || writable[0]).id : ""
    }
    // Started with --import, the file comes before the service has said which
    // calendars there are: pick one when they come (which asks again)
    onWritableChanged: if (visible && text) pickTarget()
    function ask() {
        Pim.ask("importPreview", { text: im.text, calendar: im.target }, function (r) {
            if (r.error) { im.error = r.error; return }
            im.preview = r
        })
    }
    onTargetChanged: if (visible && text) ask()

    Column {
        id: col
        width: parent.width
        spacing: 12
        Row {
            width: parent.width
            spacing: 22
            // What's in the file
            Column {
                id: leftCol
                width: (parent.width - 22) * 0.56
                spacing: 10
                Row {
                    spacing: 12
                    Rectangle {
                        width: 46; height: 56; radius: Look.boxR
                        readonly property var h: Look.hue("#16A34A")
                        color: Look.mono ? "#FFFFFF" : h.wash
                        border.width: 1; border.color: Look.mono ? "#000000" : h.line
                        Rectangle { x: 6; y: 7; width: parent.width - 12; height: 9; radius: 2; color: Look.mono ? "#000000" : parent.h.mid }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 6; text: "ICS"; color: Look.mono ? "#000000" : parent.h.ink; font.family: im.t.font; font.pixelSize: 9; font.weight: Font.Black }
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text { text: im.preview.name || im.fileName; color: im.c.text; font.family: im.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                        Text {
                            text: [im.folder ? qsTr("From %1").arg(im.folder) : "", im.preview.count !== undefined ? Look.plural(im.preview.count, qsTr("1 event"), qsTr("%1 events")) : "",
                                   im.sourceHost ? qsTr("made by %1").arg(im.sourceHost) : ""].filter(x => x).join(" · ")
                            color: im.c.muted; font.family: im.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
                Text {
                    visible: im.error !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: im.error
                    color: Look.tone("bad").ink; font.family: im.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Rectangle {
                    visible: im.error === ""
                    width: parent.width; height: Math.min(9, (im.preview.items || []).length) * 34 + 2
                    radius: Look.ir
                    color: Look.card; border.width: 1; border.color: Look.cardBorder
                    clip: true
                    ListView {
                        id: rows
                        anchors.fill: parent; anchors.margins: 1
                        model: im.preview.items || []
                        boundsBehavior: Flickable.StopAtBounds
                        delegate: Item {
                            id: ir
                            required property var modelData
                            required property int index
                            readonly property string st: modelData.state
                            readonly property var tn: st === "new" ? Look.tone("ok") : st === "changed" ? Look.tone("info") : Look.tone("none")
                            width: rows.width; height: 34
                            opacity: st === "new" || st === "changed" ? 1 : 0.6
                            Rectangle { visible: ir.index > 0; width: parent.width; height: 1; color: Look.line }
                            Text {
                                x: 10; width: 118; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight
                                text: ir.modelData.allDay ? (ir.modelData.until && ir.modelData.until - ir.modelData.start > 90000
                                                             ? Cal.format(ir.modelData.start, "d MMM") + " – " + Cal.format(ir.modelData.until - 43200, "d MMM")
                                                             : Cal.format(ir.modelData.start, "ddd d MMM yyyy"))
                                      : Cal.format(ir.modelData.start, "ddd d MMM, HH:mm")
                                color: im.c.text; font.family: im.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                            }
                            Text {
                                x: 136; width: parent.width - 136 - badge.width - 20; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight
                                text: ir.modelData.summary + (ir.modelData.recurring ? qsTr(" · repeats") : "")
                                color: im.c.text; font.family: im.t.font; font.pixelSize: Theme.fs(12)
                            }
                            Rectangle {
                                id: badge
                                anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                width: badgeText.implicitWidth + 14; height: 19; radius: Look.pillR
                                color: ir.tn.soft; border.width: 1; border.color: ir.tn.line
                                Text {
                                    id: badgeText
                                    anchors.centerIn: parent
                                    text: ir.st === "new" ? qsTr("New") : ir.st === "changed" ? qsTr("Newer") : ir.st === "holiday" ? qsTr("In %1").arg(ir.modelData.where)
                                        : qsTr("Already in %1").arg(ir.modelData.where)
                                    color: ir.tn.ink; font.family: im.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold
                                }
                            }
                        }
                    }
                }
            }
            // Where they go
            Column {
                width: (parent.width - 22) * 0.44
                spacing: 10
                Text { text: qsTr("ADD TO"); color: im.c.muted; font.family: im.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Column {
                    width: parent.width
                    spacing: 4
                    Repeater {
                        model: im.writable
                        delegate: Rectangle {
                            id: cr
                            required property var modelData
                            readonly property bool on: modelData.id === im.target
                            width: parent.width; height: 34
                            radius: Look.ir
                            color: on ? (Look.mono ? "#FFFFFF" : Look.accentSoft) : "transparent"
                            border.width: on ? 1.5 : 1; border.color: on ? (Look.mono ? "#000000" : Look.accentFill) : Look.cardBorder
                            Row {
                                x: 10; anchors.verticalCenter: parent.verticalCenter
                                spacing: 9
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 16; height: 16; radius: 8
                                    color: cr.on ? (Look.mono ? "#000000" : Look.accentFill) : "transparent"
                                    border.width: cr.on ? 0 : 1.5; border.color: Look.mono ? "#000000" : Look.cardBorder
                                    Rectangle { visible: cr.on; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: "#FFFFFF" }
                                }
                                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 10; height: 10; radius: Look.square ? 0 : 3; color: Look.dot(cr.modelData.color) }
                                Text { anchors.verticalCenter: parent.verticalCenter; text: cr.modelData.name; color: im.c.text; font.family: im.t.font; font.pixelSize: Theme.fs(12.5); font.weight: cr.on ? Font.DemiBold : Font.Normal }
                            }
                            Text {
                                anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                text: cr.modelData.source === "local" ? qsTr("this computer") : String(cr.modelData.groupWords).split(" · ").pop()
                                color: im.c.muted; font.family: im.t.font; font.pixelSize: Theme.fs(10.5)
                            }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: im.target = cr.modelData.id }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.name
                            Accessible.checked: on
                        }
                    }
                }
                Rectangle {
                    visible: (im.preview.source || "") !== ""
                    width: parent.width; height: subCol.implicitHeight + 24
                    radius: Look.ir
                    readonly property var h: Look.hue("#0891B2")
                    color: Look.mono ? "#FFFFFF" : h.wash; border.width: 1; border.color: Look.mono ? "#000000" : h.line
                    Column {
                        id: subCol
                        x: 12; y: 12; width: parent.width - 24
                        spacing: 8
                        Row {
                            spacing: 8
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; path: Look.icons.refresh; color: im.c.text }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Or subscribe, to stay up to date"); color: im.c.text; font.family: im.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: qsTr("The file says where it comes from. Subscribing checks %1 twice a day and adds a read-only calendar. Zirah connects to that site for it, nothing else.").arg(im.sourceHost)
                            color: im.c.muted; font.family: im.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15
                        }
                        IconBtn {
                            icon: "refresh"; text: qsTr("Subscribe instead…")
                            onClicked: Pim.ask("subscribe", { url: im.preview.source, name: im.preview.name || "" }, function (r) {
                                if (r.error) { im.error = r.error; return }
                                im.close()
                                im.done(qsTr("Subscribed to %1. It’s read-only and checked twice a day.").arg(im.preview.name || im.sourceHost))
                            })
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Times in the file keep their own zone and show in yours. To make a file of your own, right-click a calendar in the sidebar: Export calendar…")
                    color: im.c.muted; font.family: im.t.font; font.pixelSize: Theme.fs(11); lineHeight: 1.15
                }
            }
        }
        Item {
            width: parent.width; height: 32
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - btns.width - 12; wrapMode: Text.Wrap
                text: qsTr("Nothing in the file runs: only dates, times, titles and places are read.")
                color: im.c.muted; font.family: im.t.font; font.pixelSize: Theme.fs(11)
            }
            Row {
                id: btns
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                IconBtn { text: qsTr("Cancel"); onClicked: im.close() }
                IconBtn {
                    readonly property int n: (im.preview.fresh || 0) + (im.preview.changed || 0)
                    primary: true
                    enabled: n > 0 && im.target !== "" && im.error === ""
                    text: n === 0 ? qsTr("Nothing new") : n === 1 ? qsTr("Add 1 event") : qsTr("Add %1 events").arg(n)
                    onClicked: Pim.ask("import", { text: im.text, calendar: im.target }, function (r) {
                        if (r.error) { im.error = r.error; return }
                        im.close()
                        im.done(qsTr("%1 added to %2%3.").arg(Look.plural(r.added, qsTr("1 event"), qsTr("%1 events"))).arg(r.calendarName)
                                .arg(r.updated ? qsTr(", %1 brought up to date").arg(r.updated) : ""))
                    })
                }
            }
        }
    }
}
