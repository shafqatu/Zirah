import QtQuick
import Zirah.Ui
import Zirah.TaskManager
import "Tm.js" as Tm

// Since start-up and While on battery: what used the most over the whole
// time, from totals the system keeps anyway (each group's processor time,
// the network guard's byte counts, graphics engine time), and for the
// battery from the totals noted when the cable came out. Only two battery
// readings are known (at unplugging and now): the line between them is drawn
// straight and dashed, never as a made-up curve.
Item {
    id: view
    signal sortMenuAsked(Item anchor)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tok: Tm.x(t, c)
    readonly property var f: Monitor.sinceFacts
    readonly property bool battery: Monitor.sinceMode === "battery"
    readonly property bool showNet: !battery
    readonly property var widths: showNet ? ({ name: 0.30, cputime: 0.20, net: 0.18, share: 0.20, kind: 0.12 })
                                          : ({ name: 0.36, cputime: 0.25, net: 0, share: 0.25, kind: 0.14 })
    function w(k) { return Math.floor(list.width * widths[k]) }
    readonly property var sorts: battery
        ? [{ key: "share", label: qsTr("Est. power, share"), note: qsTr("Estimated") },
           { key: "cputime", label: qsTr("Processor time"), note: "" },
           { key: "name", label: qsTr("Name"), note: qsTr("A to Z") },
           { key: "kind", label: qsTr("Kind"), note: qsTr("Apps first") }]
        : [{ key: "share", label: qsTr("Est. power, share"), note: qsTr("Estimated") },
           { key: "cputime", label: qsTr("Processor time"), note: "" },
           { key: "net", label: qsTr("Network used"), note: "" },
           { key: "name", label: qsTr("Name"), note: qsTr("A to Z") },
           { key: "kind", label: qsTr("Kind"), note: qsTr("Apps first") }]
    function sortName(k) { for (const s of sorts) if (s.key === k) return s.label; return sorts[0].label }

    // ---- over what time, group, sort ----
    Item {
        id: tools
        x: 16; width: parent.width - 32; height: 50
        Segmented {
            id: spans
            anchors.verticalCenter: parent.verticalCenter
            current: Monitor.sinceMode
            options: {
                const o = [{ label: qsTr("Since start-up") + (view.f.started ? "  " + view.f.started : ""), value: "start",
                             tip: qsTr("What used the most since the computer started") }]
                if (view.f.hasBattery)
                    o.push({ label: qsTr("While on battery") + (view.f.span ? "  " + view.f.span : ""), value: "battery",
                             tip: qsTr("What used the most since the cable last came out") })
                return o
            }
            onPicked: (v) => Monitor.sinceMode = v
        }
        SortButton {
            id: sortButton
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            name: view.sortName(Monitor.sinceSort)
            up: Monitor.sinceSortUp
            onClicked: view.sortMenuAsked(sortButton)
        }
        Row {
            anchors.right: sortButton.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            visible: tools.width - spans.width - sortButton.width > width + 40
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Group by kind")
                color: view.c.text
                font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                MouseArea { anchors.fill: parent; onClicked: Monitor.sinceGrouped = !Monitor.sinceGrouped }
            }
            Toggle {
                anchors.verticalCenter: parent.verticalCenter
                checked: Monitor.sinceGrouped
                name: qsTr("Group by kind")
                onToggled: (on) => Monitor.sinceGrouped = on
            }
        }
    }

    // ---- the battery, and how long ----
    Item {
        id: top
        anchors.top: tools.bottom
        x: 16; width: parent.width - 32
        height: strip.visible ? 92 : Math.max(card.implicitHeight, say.implicitHeight)
        Item {
            id: strip
            visible: view.f.hasBattery === true
            width: parent.width - card.width - 16; height: parent.height
            Row {
                id: stripTitle
                spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: Tm.glyphs.battery; color: view.c.muted }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Battery: at unplugging and now")
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold
                }
            }
            Item {
                id: track
                anchors.top: stripTitle.bottom; anchors.topMargin: 4
                width: parent.width; height: 56
                readonly property real outX: Math.round(width * (view.f.outFraction || 0))
                readonly property real inX: Math.round(width * (view.f.inFraction || 1))
                readonly property bool known: view.f.batteryKnown === true
                // before the cable came out (not known in detail: left plain)
                Rectangle {
                    width: track.known ? track.outX : parent.width; height: parent.height
                    radius: view.c.square ? 0 : 4
                    color: view.tok.track
                    opacity: 0.7
                }
                // on battery
                Rectangle {
                    visible: track.known
                    x: track.outX; width: Math.max(2, track.inX - track.outX); height: parent.height
                    radius: view.c.square ? 0 : 4
                    color: view.c.mono ? view.c.bg : Tm.A(view.tok.battFill, view.t.dark ? 0.16 : 0.1)
                    border.width: 1
                    border.color: view.c.mono ? view.c.text : Tm.A(view.tok.battFill, 0.45)
                }
                // plugged in again (known: no unplugging since, or it would be noted)
                Rectangle {
                    visible: track.known && !view.f.onBattery && track.inX < track.width - 1
                    x: track.inX; width: track.width - track.inX; height: parent.height
                    radius: view.c.square ? 0 : 4
                    color: view.tok.track
                }
                // the two readings, joined by a straight dashed line
                Canvas {
                    id: line
                    visible: track.known && (view.f.outPercent ?? -1) >= 0 && (view.f.endPercent ?? -1) >= 0
                    anchors.fill: parent
                    readonly property real y0: 6 + (100 - (view.f.outPercent || 0)) / 100 * (height - 12)
                    readonly property real y1: 6 + (100 - (view.f.endPercent || 0)) / 100 * (height - 12)
                    readonly property color ink: view.tok.battFill
                    onY0Changed: requestPaint()
                    onY1Changed: requestPaint()
                    onInkChanged: requestPaint()
                    onWidthChanged: requestPaint()
                    onPaint: {
                        const g = getContext("2d")
                        g.reset()
                        g.strokeStyle = ink
                        g.fillStyle = ink
                        g.lineWidth = 2
                        g.setLineDash([4, 3])
                        g.beginPath(); g.moveTo(track.outX, y0); g.lineTo(track.inX, y1); g.stroke()
                        g.setLineDash([])
                        for (const p of [[track.outX, y0], [track.inX, y1]]) { g.beginPath(); g.arc(p[0], p[1], 3.5, 0, Math.PI * 2); g.fill() }
                    }
                }
                // inside the stretch when they fit; else just before it (the time before the cable
                // came out is plain); else after it, where "Plugged in" then gives way
                Text {
                    id: stretchText
                    visible: track.known
                    readonly property bool inside: track.inX - track.outX >= implicitWidth + 16
                    readonly property bool before: !inside && track.outX >= implicitWidth + 16
                    x: inside ? track.outX + 8 : before ? track.outX - implicitWidth - 8 : Math.min(track.inX + 8, track.width - implicitWidth - 4)
                    y: 5
                    text: view.f.stretchWords || ""
                    color: view.c.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                }
                Text {
                    visible: track.known && !view.f.onBattery && track.width - track.inX > implicitWidth + 12
                             && (stretchText.inside || stretchText.before)
                    x: track.inX + 6; y: 5
                    text: qsTr("Plugged in")
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
                Text {
                    visible: !track.known
                    anchors.centerIn: parent
                    width: parent.width - 24
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: view.f.batteryTip || ""
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
                }
                HoverHandler { id: stripHover }
                HoverTip {
                    target: track; hovered: stripHover.hovered && track.known
                    text: qsTr("Zirah notes the battery when the cable comes out and reads it now. The line between the two is drawn straight: what happened in between isn’t measured.")
                }
            }
            Item {
                anchors.top: track.bottom; anchors.topMargin: 2
                width: parent.width; height: 14
                Text { id: startText; text: view.f.startLabel || ""; color: view.tok.muted2; font.family: view.t.font; font.pixelSize: Theme.fs(10.5) }
                Text {
                    id: outText
                    visible: track.known && track.outX > 90 && track.outX < track.width - 90
                    x: track.outX - implicitWidth / 2
                    text: view.f.outLabel || ""
                    color: view.tok.muted2; font.family: view.t.font; font.pixelSize: Theme.fs(10.5)
                }
                // when it went back in, where there's room between the others (the card says it too)
                Text {
                    visible: track.known && !view.f.onBattery && text !== ""
                             && x > (outText.visible ? outText.x + outText.implicitWidth : startText.implicitWidth) + 10
                             && x + implicitWidth < parent.width - nowText.implicitWidth - 10
                    x: Math.round(track.inX - implicitWidth / 2)
                    text: view.f.pluggedLabel || ""
                    color: view.tok.muted2; font.family: view.t.font; font.pixelSize: Theme.fs(10.5)
                }
                Text { id: nowText; anchors.right: parent.right; text: view.f.nowLabel || ""; color: view.tok.muted2; font.family: view.t.font; font.pixelSize: Theme.fs(10.5) }
            }
        }
        // without a battery: the sentence sits here, beside the card
        Rectangle {
            id: say
            visible: !strip.visible && (view.f.summary || "") !== ""
            width: parent.width - card.width - 16
            implicitHeight: sayText.implicitHeight + 18
            height: parent.height
            radius: view.c.itemRadius
            color: view.c.mono ? view.c.bg : Tm.A(view.tok.acc, view.t.dark ? 0.12 : 0.06)
            border.width: 1; border.color: view.c.mono ? view.c.text : Tm.A(view.tok.acc, 0.25)
            Text { id: sayText; x: 12; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 24; wrapMode: Text.WordWrap; textFormat: Text.StyledText; text: view.f.summary || ""; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15 }
        }
        Rectangle {
            id: card
            anchors.right: parent.right
            visible: (view.f.cardTitle || "") !== ""
            width: 210
            implicitHeight: cardCol.implicitHeight + 24
            height: parent.height
            radius: view.c.itemRadius
            color: view.tok.tileBg
            border.width: 1; border.color: view.c.mono ? view.c.text : view.c.cardBorder
            Column {
                id: cardCol
                x: 12; width: parent.width - 24
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text { text: view.f.cardTitle || ""; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                Text { text: view.f.cardValue || ""; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold }
                Text { width: parent.width; visible: text !== ""; wrapMode: Text.WordWrap; text: view.f.cardText || ""; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.1 }
            }
        }
    }

    // ---- where it went, in one sentence ----
    Rectangle {
        id: sayBelow
        visible: strip.visible && (view.f.summary || "") !== ""
        anchors.top: top.bottom; anchors.topMargin: 10
        x: 16; width: parent.width - 32
        height: visible ? sayBelowText.implicitHeight + 18 : 0
        radius: view.c.itemRadius
        color: view.c.mono ? view.c.bg : Tm.A(view.tok.acc, view.t.dark ? 0.12 : 0.06)
        border.width: 1; border.color: view.c.mono ? view.c.text : Tm.A(view.tok.acc, 0.25)
        Text { id: sayBelowText; x: 12; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 24; wrapMode: Text.WordWrap; textFormat: Text.StyledText; text: view.f.summary || ""; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15 }
    }

    // ---- the columns ----
    Item {
        id: header
        anchors.top: sayBelow.visible ? sayBelow.bottom : top.bottom; anchors.topMargin: 10
        x: 16; width: parent.width - 32; height: 30
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider }
        Row {
            Repeater {
                model: [["name", qsTr("Name")], ["cputime", qsTr("Processor time")], ["net", qsTr("Network used")],
                        ["share", qsTr("Est. power, share")], ["kind", qsTr("Kind")]]
                delegate: ListHead {
                    required property var modelData
                    visible: view.widths[modelData[0]] > 0
                    width: view.w(modelData[0])
                    key: modelData[0]
                    label: modelData[1]
                    numeric: false
                    on: Monitor.sinceSort === key
                    up: Monitor.sinceSortUp
                    tip: on ? qsTr("%1: click to reverse").arg(Monitor.directionWords(key, Monitor.sinceSortUp)) : qsTr("Sort by %1").arg(label)
                    onClicked: Monitor.sortColumn("since", key)
                }
            }
        }
    }

    ListView {
        id: list
        anchors.top: header.bottom; anchors.bottom: footer.top
        x: 16; width: parent.width - 32
        clip: true
        model: Monitor.since
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        reuseItems: true
        Accessible.role: Accessible.Table
        Accessible.name: view.battery ? qsTr("While on battery") : qsTr("Since start-up")
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                list.contentY = Math.max(list.originY, Math.min(list.originY + list.contentHeight - list.height, list.contentY - dy))
            }
        }
        footer: Item { width: 1; height: 8 }
        delegate: Item {
            id: row
            required property string key
            required property string kind
            required property string group
            required property string name
            required property string sub
            required property string appId
            required property string icon
            required property string picture
            required property string glyph
            required property string label
            required property int count
            required property string kindWord
            required property string cpuTime
            required property real cpuBar
            required property string netText
            required property real netBar
            required property string shareText
            required property real shareBar
            width: ListView.view.width
            height: kind === "header" ? 30 : 40
            Accessible.role: kind === "header" ? Accessible.StaticText : Accessible.Row
            Accessible.name: kind === "header" ? label : [name, cpuTime, view.showNet ? netText : "", shareText, kindWord].filter(v => v).join(", ")

            Row {
                visible: row.kind === "header"
                x: 8; y: 10
                spacing: 8
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8; height: 8; radius: view.c.square ? 0 : 4
                    color: view.c.mono ? view.c.text : (Tm.groupHue[row.group] || view.c.muted)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.label.toUpperCase()
                    color: view.c.muted
                    font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold; font.letterSpacing: 0.5
                    Accessible.role: Accessible.Heading
                }
                Text { anchors.verticalCenter: parent.verticalCenter; text: row.count; color: view.tok.muted2; font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            }

            Item {
                visible: row.kind === "row"
                anchors.fill: parent
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.tok.rowLine }
                NameCell {
                    id: nameCell
                    width: view.w("name"); height: parent.height
                    rowName: row.name; rowSub: row.sub
                    appId: row.appId; iconName: row.icon; picture: row.picture
                    glyph: row.glyph !== "" ? row.glyph : (row.group === "app" ? "window" : "program")
                }
                BarCell { x: nameCell.width; width: view.w("cputime"); text: row.cpuTime; bar: row.cpuBar; res: "cpu"; lit: Monitor.sinceSort === "cputime" }
                BarCell { visible: view.showNet; x: nameCell.width + view.w("cputime"); width: view.w("net"); text: row.netText; bar: row.netBar; res: "net"; lit: Monitor.sinceSort === "net" }
                BarCell { x: nameCell.width + view.w("cputime") + view.w("net"); width: view.w("share"); text: row.shareText; bar: row.shareBar; res: "power"; lit: Monitor.sinceSort === "share" }
                Item {
                    x: nameCell.width + view.w("cputime") + view.w("net") + view.w("share"); width: view.w("kind"); height: parent.height
                    Rectangle { anchors.fill: parent; visible: Monitor.sinceSort === "kind" && !view.c.mono; color: view.tok.wash }
                    Rectangle {
                        readonly property var k: Tm.hueTone(Tm.groupHue[row.group] || "#64748B", view.t, view.c)
                        x: 6; anchors.verticalCenter: parent.verticalCenter
                        width: kindText.implicitWidth + 14; height: 20
                        radius: view.c.chipRadius
                        color: k.soft
                        border.width: view.c.mono ? 1 : 0; border.color: k.line
                        Text { id: kindText; anchors.centerIn: parent; text: row.kindWord; color: parent.k.ink; font.family: view.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                    }
                }
            }
        }
        // nothing to show
        Text {
            visible: list.count === 0
            anchors.centerIn: parent
            width: parent.width - 60
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: view.battery && view.f.batteryKnown !== true ? (view.f.batteryTip || qsTr("Nothing noted yet."))
                                                               : qsTr("Nothing has used enough to show yet.")
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(13)
        }
    }
    ScrollBar { flickable: list; anchors.right: parent.right; anchors.rightMargin: 2; y: list.y + 2; height: list.height - 4 }

    Item {
        id: footer
        anchors.bottom: parent.bottom
        x: 16; width: parent.width - 32
        height: Math.max(Theme.footerHeight, footText.implicitHeight + 8)
        Rectangle { width: parent.width; height: 1; color: view.c.divider }
        Text {
            id: footText
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            text: view.f.footer || ""
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    component BarCell: Item {
        id: cell
        property string text: ""
        property real bar: 0
        property string res: "cpu"
        property bool lit: false
        readonly property var rc: Tm.res(res, view.t)
        height: 40
        Rectangle { anchors.fill: parent; visible: cell.lit && !view.c.mono; color: view.tok.wash }
        Column {
            x: 6; width: parent.width - 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3
            Text {
                text: cell.text
                color: view.c.text
                font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: cell.lit ? Font.Bold : Font.DemiBold
                font.features: { "tnum": 1 }
            }
            Rectangle {
                width: parent.width; height: 6
                radius: view.c.square ? 0 : 3
                color: view.tok.track
                border.width: view.c.mono ? 1 : 0; border.color: view.c.text
                clip: true
                Rectangle {
                    width: cell.bar > 0 ? Math.max(3, parent.width * cell.bar) : 0; height: parent.height
                    radius: parent.radius
                    color: view.c.mono ? view.c.text : cell.rc.line
                }
            }
        }
    }
}
