import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint
import "DiaryLook.js" as Look

// Every locker's week on one page (the board LockerDiary, "Every locker"):
// what stands out, then a row for each app with a small sign for each kind of
// thing it did on a day. A day opens that day, the name its page.
Column {
    id: view
    property var owner
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tone: AiPaint.tones(t, c)
    readonly property real scale1: Math.max(1, Theme.textScale)
    readonly property bool wide: width / Theme.textScale > 640
    readonly property var week: Diary.week
    readonly property var days: week.days || []
    readonly property var apps: week.apps || []
    // Two at most, and not the same app twice
    readonly property var standsOut: {
        const out = []
        for (const u of week.unusual || []) if (out.length < 2 && !out.some((o) => o.key === u.key)) out.push(u)
        return out
    }
    property bool everyRow: false
    readonly property int few: 14

    function dayName(iso) { const n = Look.daysAgo(iso); return n === 0 ? qsTr("today") : n === 1 ? qsTr("yesterday") : Say.date(Look.dateOf(iso), "dddd") }
    function standTitle(u) {
        const n = Look.daysAgo(u.day)
        if (u.kind === "crashes") return qsTr("%1 closed by itself %n times", "", u.n).arg(u.name)
        if (u.kind === "sites") return n === 0 ? qsTr("%1 reached %n sites today", "", u.n).arg(u.name) : n === 1 ? qsTr("%1 reached %n sites yesterday", "", u.n).arg(u.name) : qsTr("%1 reached %n sites on %2", "", u.n).arg(u.name).arg(dayName(u.day))
        return n === 0 ? qsTr("%1 opened %n files today", "", u.n).arg(u.name) : n === 1 ? qsTr("%1 opened %n files yesterday", "", u.n).arg(u.name) : qsTr("%1 opened %n files on %2", "", u.n).arg(u.name).arg(dayName(u.day))
    }
    function standText(u) {
        if (u.kind === "crashes") return u.update ? (Look.daysAgo(u.update) === 0 ? qsTr("All since today’s update.") : Look.daysAgo(u.update) === 1 ? qsTr("All since yesterday’s update.") : qsTr("All since the update on %1.").arg(dayName(u.update))) : qsTr("All in the last days.")
        const before = u.usual > 0 ? qsTr("It never did more than %1 in a day before.").arg(u.usual) : qsTr("It never did that before.")
        return u.kind === "files" ? before + " " + (u.online ? qsTr("It was online that day too.") : qsTr("It went nowhere online.")) : before
    }
    function sum(a) {
        const x = a.total || {}, out = []
        if (x.files > 0) out.push(Look.files(x.files))
        if (x.sites > 0) out.push(Look.sites(x.sites))
        else if (x.files > 0) out.push(qsTr("no sites"))
        if (x.camera >= 60) out.push(qsTr("%1 on camera").arg(Look.spent(x.camera)))
        else if (x.mic >= 60) out.push(qsTr("%1 on the microphone").arg(Look.spent(x.mic)))
        if (out.length === 0) out.push(x.minutes > 0 ? qsTr("opened, nothing more") : qsTr("not used"))
        return Say.digits(out.slice(0, 2).join(", "))
    }
    function signsOf(d) {
        const out = []
        if (d.files > 0) out.push("file")
        if (d.sites > 0 || d.stopped > 0) out.push("net")
        if (d.mic > 0) out.push("mic")
        if (d.camera > 0) out.push("camera")
        if (d.passwords > 0) out.push("key")
        return out
    }
    function signWords(k) { return k === "file" ? qsTr("Files") : k === "net" ? qsTr("Internet") : k === "mic" ? qsTr("Microphone") : k === "camera" ? qsTr("Camera") : qsTr("Password") }

    component Words: Text {
        textFormat: Text.PlainText
        color: view.c.text
        font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        wrapMode: Text.Wrap
    }

    DiaryCrumbs {
        owner: view.owner
        title: qsTr("Diary")
        sub: qsTr("What every app did in its locker, the last 7 days")
        PushButton { text: qsTr("Settings…"); onClicked: view.owner.go("settings") }
    }

    // ---- what the signs mean
    Flow {
        width: parent.width
        spacing: 16
        visible: view.apps.length > 0
        Repeater {
            model: ["file", "net", "mic", "camera", "key"]
            delegate: Row {
                required property string modelData
                readonly property var k: Look.kind(modelData, view.t, view.c)
                spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.1; path: parent.k.d; color: parent.k.ink }
                Words { text: view.signWords(parent.modelData); color: view.c.muted; font.pixelSize: Theme.fs(12); wrapMode: Text.NoWrap }
            }
        }
    }

    // ---- what stands out: plain counting, no AI
    Grid {
        id: outGrid
        width: parent.width
        visible: view.standsOut.length > 0
        columns: view.wide ? 2 : 1
        spacing: 12
        property real tallest: 0
        Repeater {
            id: outCards
            model: view.standsOut
            delegate: Rectangle {
                id: out
                required property var modelData
                readonly property var app: view.apps.find((a) => a.key === modelData.key) || { key: modelData.key, name: modelData.name }
                readonly property real need: Math.max(62, outTexts.implicitHeight + 24)
                width: view.standsOut.length === 1 || !view.wide ? outGrid.width : (outGrid.width - outGrid.spacing) / 2
                height: view.wide ? Math.max(need, ...Array.from({ length: outCards.count }, (_, i) => outCards.itemAt(i) ? outCards.itemAt(i).need : 0)) : need
                radius: view.c.radius
                color: view.tone.warn.soft
                border.width: view.c.mono ? 1.5 : 1; border.color: view.tone.warn.line
                DiaryIcon { id: outIcon; x: 14; anchors.verticalCenter: parent.verticalCenter; size: 38; app: out.app }
                Column {
                    id: outTexts
                    anchors.left: outIcon.right; anchors.leftMargin: 12
                    anchors.right: outButton.left; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Words { width: parent.width; text: Say.digits(view.standTitle(out.modelData)); font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Words { width: parent.width; text: Say.digits(view.standText(out.modelData)); color: view.c.mono ? view.c.text : view.c.muted; font.pixelSize: Theme.fs(12) }
                }
                PushButton {
                    id: outButton
                    anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    readonly property bool back: out.modelData.kind === "crashes" && out.app.ways === true
                    text: back ? qsTr("Put it back…") : Look.daysAgo(out.modelData.day) === 0 ? qsTr("See today") : Look.daysAgo(out.modelData.day) === 1 ? qsTr("See yesterday") : qsTr("See %1").arg(view.dayName(out.modelData.day))
                    fontSize: 12.5
                    onClicked: view.owner.open(out.modelData.key, back ? "back" : Look.daysAgo(out.modelData.day) === 0 ? "" : out.modelData.day)
                }
            }
        }
    }

    // ---- the table ---------------------------------------------------------------------------
    readonly property real nameWidth: Math.round((wide ? 176 : 132) * scale1)
    readonly property real sumWidth: wide ? Math.max(120, Math.round(150 * scale1)) : 0
    readonly property real cellWidth: Math.max(30, Math.min(64, (width - 32 - nameWidth - sumWidth - 6 * 6 - 12) / 7))
    Card {
        width: parent.width
        visible: view.apps.length > 0
        Item {
            width: parent.width; height: headText.implicitHeight + 18
            Words { id: headText; x: 16; y: 10; text: qsTr("App"); color: view.c.muted; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            Row {
                x: 16 + view.nameWidth; y: 10
                spacing: 6
                Repeater {
                    model: view.days
                    delegate: Words { required property string modelData; width: view.cellWidth; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.NoWrap; fontSizeMode: view.cellWidth < 50 ? Text.HorizontalFit : Text.FixedSize; minimumPixelSize: 8; text: Say.date(Look.dateOf(modelData), "ddd d"); color: modelData === view.week.today ? view.c.text : view.c.muted; font.pixelSize: Theme.fs(11.5); font.weight: modelData === view.week.today ? Font.Bold : Font.Medium }
                }
            }
        }
        Repeater {
            model: view.everyRow ? view.apps : view.apps.slice(0, view.few)
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                width: parent.width; height: Math.max(50, rowTexts.implicitHeight + 14)
                Rectangle { width: parent.width; height: 1; color: view.c.divider }
                Rectangle {
                    x: 8; width: view.nameWidth + 2; y: 4; height: parent.height - 8
                    radius: view.c.square ? 0 : 8
                    color: nameMouse.containsMouse && !view.c.mono ? view.c.hover : "transparent"
                    border.width: rowName.activeFocus ? 2 : 0; border.color: view.c.accent
                }
                DiaryIcon { id: rowIcon; x: 16; anchors.verticalCenter: parent.verticalCenter; size: 32; app: row.modelData }
                Column {
                    id: rowTexts
                    anchors.left: rowIcon.right; anchors.leftMargin: 10
                    width: view.nameWidth - 32 - 10 - 8
                    anchors.verticalCenter: parent.verticalCenter
                    Words {
                        id: rowName
                        width: parent.width; maximumLineCount: 2; elide: Text.ElideRight
                        text: row.modelData.name; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        font.underline: view.c.mono && nameMouse.containsMouse
                        activeFocusOnTab: true
                        Keys.onReturnPressed: view.owner.open(row.modelData.key)
                        Accessible.role: Accessible.Link; Accessible.name: row.modelData.name + ", " + rowKind.text + ", " + view.sum(row.modelData)
                    }
                    Words { id: rowKind; width: parent.width; maximumLineCount: 1; elide: Text.ElideRight; text: row.modelData.here === false ? qsTr("No longer here") : Look.kindWords(row.modelData); color: view.c.muted; font.pixelSize: Theme.fs(11.5) }
                }
                MouseArea { id: nameMouse; x: 8; width: view.nameWidth + 2; height: parent.height; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: view.owner.open(row.modelData.key) }
                Row {
                    x: 16 + view.nameWidth; anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Repeater {
                        model: row.modelData.days
                        delegate: Rectangle {
                            id: cell
                            required property var modelData
                            readonly property var signs: view.signsOf(modelData)
                            readonly property bool hot: modelData.hot === true
                            readonly property bool any: signs.length > 0 || modelData.minutes > 0
                            width: view.cellWidth; height: 38
                            radius: view.c.square ? 0 : 7
                            color: hot ? view.tone.warn.soft : view.c.mono ? "transparent" : any ? (cellMouse.containsMouse ? Paint.alpha(view.c.accent, 0.16) : view.tone.none.soft) : "transparent"
                            border.width: hot ? (view.c.mono ? 2 : 1.5) : view.c.mono && any ? 1 : 0
                            border.color: hot ? view.tone.warn.line : view.c.text
                            // Its day and what happened: the screen reader's words and the tip
                            readonly property string words: Say.date(Look.dateOf(modelData.day), "ddd d") + ": " + (signs.length > 0 ? signs.map(view.signWords).join(", ") : any ? qsTr("opened") : qsTr("not used"))
                            Accessible.role: Accessible.Button
                            Accessible.name: words
                            Grid {
                                anchors.centerIn: parent
                                columns: cell.signs.length <= 2 ? 2 : cell.signs.length === 3 && cell.width >= 50 ? 3 : 2
                                spacing: 3
                                horizontalItemAlignment: Grid.AlignHCenter
                                Repeater {
                                    model: cell.signs
                                    delegate: PathIcon { required property string modelData; readonly property var k: Look.kind(modelData, view.t, view.c); size: 13; lineWidth: 2.2; path: k.d; color: cell.hot ? view.tone.warn.ink : k.ink }
                                }
                            }
                            // Open that day, and nothing more
                            Rectangle { visible: cell.any && cell.signs.length === 0; anchors.centerIn: parent; width: 5; height: 5; radius: view.c.square ? 0 : 2.5; color: view.c.muted }
                            MouseArea { id: cellMouse; anchors.fill: parent; enabled: cell.any; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: view.owner.open(row.modelData.key, cell.modelData.day === view.week.today ? "" : cell.modelData.day) }
                            HoverTip { target: cell; hovered: cellMouse.containsMouse; text: cell.words }
                        }
                    }
                }
                Words {
                    visible: view.wide
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    width: row.width - 16 - (16 + view.nameWidth + 7 * view.cellWidth + 36 + 12)
                    maximumLineCount: 2; elide: Text.ElideRight
                    text: view.sum(row.modelData); color: view.c.muted; font.pixelSize: Theme.fs(12)
                }
            }
        }
        Item {
            visible: view.apps.length > view.few
            width: parent.width; height: moreText.implicitHeight + 18
            Rectangle { width: parent.width; height: 1; color: view.c.divider }
            Words {
                id: moreText
                anchors.centerIn: parent
                text: view.everyRow ? qsTr("Show fewer") : qsTr("Show all %n apps", "", view.apps.length)
                color: view.c.mono ? view.c.text : view.c.accent; font.weight: Font.DemiBold
                MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: view.everyRow = !view.everyRow }
            }
        }
    }

    // ---- nothing yet
    Card {
        visible: view.apps.length === 0
        width: parent.width
        Column {
            width: parent.width
            topPadding: 34; bottomPadding: 34
            spacing: 8
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 56; height: 56; radius: view.c.square ? 0 : 14
                color: view.c.mono ? view.c.bg : Paint.alpha(view.c.accent, 0.12)
                border.width: view.c.mono ? 1.5 : 0; border.color: view.c.text
                PathIcon { anchors.centerIn: parent; size: 28; lineWidth: 1.7; path: Look.icons.book; color: view.c.mono ? view.c.text : view.c.accent }
            }
            Words { width: parent.width - 60; x: 30; horizontalAlignment: Text.AlignHCenter; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    text: !Diary.answered ? qsTr("Looking…") : Diary.silent ? qsTr("The diary doesn’t answer right now.") : qsTr("Nothing is written down yet") }
            Words { visible: Diary.answered && !Diary.silent; width: parent.width - 60; x: 30; horizontalAlignment: Text.AlignHCenter; color: view.c.muted
                    text: qsTr("Windows apps, apps from a Linux box and apps from Zirah Store are written down here once they’re used. Zirah’s own apps aren’t.") }
        }
    }
    Words { width: parent.width; color: view.c.muted; font.pixelSize: Theme.fs(12); text: qsTr("Kept on this computer, for your account only.") }
}
