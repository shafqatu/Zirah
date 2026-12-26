import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// How the report is made: from six records Zirah keeps anyway, added up by
// fixed rules, into one page in the home folder.
PageBody {
    id: page
    edge: 22
    spacing: 14
    readonly property var records: [
        { hue: WeekLook.blue, icon: "shield", title: qsTr("Firewall log"), text: qsTr("Which app, where, how much"), kept: qsTr("Kept 30 days") },
        { hue: WeekLook.pink, icon: "camera", title: qsTr("Camera and microphone log"), text: qsTr("Which app, when, how long"), kept: qsTr("Kept 8 days") },
        { hue: WeekLook.teal, icon: "refresh", title: qsTr("Update history"), text: qsTr("What came, what went back"), kept: qsTr("The last 100", "updates") },
        { hue: WeekLook.brown, icon: "file", title: qsTr("Backup history"), text: qsTr("When, and if it worked", "a backup"), kept: qsTr("From Backup", "where a record comes from: Zirah Backup") },
        { hue: WeekLook.slate, icon: "disk", title: qsTr("Disk health and crashes"), text: qsTr("Health, space, what stopped"), kept: qsTr("From Console and the diary", "where a record comes from: the app Console, and the diary of apps in lockers") },
        { hue: WeekLook.teal, icon: "steth", title: qsTr("The monthly check-up"), text: qsTr("What it found worth a look", "Zirah Doctor's monthly check-up"), kept: qsTr("From Zirah Doctor, when it’s on", "where a record comes from") }]
    Column {
        Layout.fillWidth: true
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Made from what Zirah writes down anyway"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Six small records on this computer, added up once a week."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
    }
    Item {
        id: scene
        Layout.fillWidth: true; Layout.fillHeight: true
        // As drawn, or as tall as the records' words need (Urdu's Nastaliq, larger text): the page scrolls then
        Layout.minimumHeight: Math.max(400, count * need + (count - 1) * gap)
        Layout.maximumHeight: Math.max(470, Layout.minimumHeight)
        readonly property int count: page.records.length
        readonly property real gap: 11
        readonly property real rowH: (height - (count - 1) * gap) / count
        // The tallest record's words, with a little room (its card measures them)
        property real need: 0
        function measure() {
            let most = 0
            for (let i = 0; i < rows.count; ++i) most = Math.max(most, rows.itemAt(i) ? rows.itemAt(i).need : 0)
            need = most
        }
        readonly property real leftW: Math.round(width * 0.296)
        readonly property real deskX: Math.round(width * 0.412)
        readonly property real deskW: Math.round(width * 0.262)
        readonly property real pictureH: Math.round(Math.min(height, 470) * 0.455)
        Canvas {
            anchors.fill: parent
            property bool upright: false       // (turned with the window, for languages read from the right)
            readonly property string now: [width, height, Theme.t.style, WeekLook.dk, WeekLook.ink].join()
            onNowChanged: requestPaint()
            onPaint: {
                const g = getContext("2d"); g.reset()
                g.lineWidth = 2; g.lineCap = "round"; g.setLineDash([0.6, 2.6])
                page.records.forEach((r, i) => {
                    const y1 = (scene.rowH + scene.gap) * i + scene.rowH / 2, y2 = scene.pictureH + (i - 1) * 22, x1 = scene.leftW + 2, x2 = scene.deskX - 2, m = (x1 + x2) / 2
                    g.strokeStyle = WeekLook.hue(r.hue).ink
                    g.beginPath(); g.moveTo(x1, y1); g.bezierCurveTo(m, y1, m, y2, x2, y2); g.stroke()
                })
            }
        }
        Repeater {
            id: rows
            model: page.records
            onItemAdded: scene.measure()
            delegate: PlainCard {
                id: record
                required property var modelData
                required property int index
                readonly property real need: Math.max(box.size, recordWords.implicitHeight) + 12
                onNeedChanged: scene.measure()
                y: (scene.rowH + scene.gap) * index; width: scene.leftW; height: scene.rowH
                clip: true
                Rectangle { x: 0; width: 7; height: parent.height; topLeftRadius: record.radius; bottomLeftRadius: record.radius; color: WeekLook.mono ? WeekLook.ink : WeekLook.hue(record.modelData.hue).mid }
                IconBox { id: box; x: 22; anchors.verticalCenter: parent.verticalCenter; size: 32; path: WeekLook.icons[record.modelData.icon]; hue: record.modelData.hue }
                Column {
                    id: recordWords
                    anchors { left: box.right; leftMargin: 11; right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    Text { width: parent.width; elide: Text.ElideRight; text: record.modelData.title; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: record.modelData.text; color: Theme.c.text; opacity: 0.8; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    Text { width: parent.width; elide: Text.ElideRight; text: record.modelData.kept; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
        }
        HeroCard {
            x: scene.deskX; width: scene.deskW; height: scene.height
            Professor { anchors.horizontalCenter: parent.horizontalCenter; y: scene.pictureH - height + 1; width: scene.pictureH - 10; height: width; move: "draws" }
            Rectangle { y: scene.pictureH; width: parent.width; height: 1; color: WeekLook.hero(WeekLook.coat).border }
            Column {
                id: steps
                x: 16; width: parent.width - 28
                y: scene.pictureH + (parent.height - scene.pictureH - height) / 2
                spacing: Math.max(8, (scene.height - scene.pictureH - 130) / 4)
                Repeater {
                    model: [{ icon: "sum", title: qsTr("Adds it up"), text: qsTr("No guessing: sums and counts") },
                            { icon: "layers", title: qsTr("Compares", "the professor compares this week"), text: qsTr("with the four weeks before") },
                            { icon: "pen", title: qsTr("Picks the words"), text: qsTr("ready sentences, in your language") }]
                    delegate: Item {
                        id: step
                        required property var modelData
                        width: steps.width; height: Math.max(34, words.implicitHeight)
                        IconBox { id: sign; anchors.verticalCenter: parent.verticalCenter; size: 32; path: WeekLook.icons[step.modelData.icon]; hue: WeekLook.coat }
                        TwoLines { id: words; anchors { left: sign.right; leftMargin: 11; right: parent.right; verticalCenter: parent.verticalCenter } spacing: 0; titleSize: 13; textSize: 12; title: step.modelData.title; text: step.modelData.text }
                    }
                }
            }
        }
        PathIcon { x: scene.deskX + scene.deskW + (sheet.x - scene.deskX - scene.deskW - size) / 2 - 2; y: scene.height / 2 - size / 2; size: 30; lineWidth: 2.2; path: "M4 12h16 M14 6l6 6-6 6"; color: WeekLook.heroInk }
        // The page itself, a little askew
        Item {
            id: sheet
            width: Math.round(scene.width * 0.245); height: Math.round(width * 1.12)
            x: scene.width - width - 6; y: (scene.height - height) / 2 - 12
            rotation: -2
            Rectangle { visible: !WeekLook.mono; x: 2; y: 5; width: parent.width; height: parent.height; color: Qt.rgba(0, 0, 0, 0.12); antialiasing: true }
            Rectangle { visible: WeekLook.mono; x: 3; y: 3; width: parent.width; height: parent.height; color: WeekLook.ink; antialiasing: true }
            Rectangle { anchors.fill: parent; color: WeekLook.mono ? WeekLook.paper : WeekLook.dk ? "#2E2D2A" : "#FFFDF6"; border.width: 1; border.color: WeekLook.mono ? WeekLook.ink : WeekLook.dk ? WeekLook.w(0.16) : "#E3DDCB"; antialiasing: true }
            Column {
                x: 18; y: 18; width: parent.width - 36
                spacing: 8
                Text { text: Weekly.weeks.length ? Weekly.weeks[0].title : qsTr("Week %1").arg(52); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); antialiasing: true }
                Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: Weekly.weeks.length ? Weekly.report(Weekly.weeks[0].key).headline : qsTr("A quiet week"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.Bold; antialiasing: true }
                Rectangle { width: parent.width; height: 20; color: WeekLook.mono ? WeekLook.ink : WeekLook.oddFill; antialiasing: true }
                Item {
                    width: parent.width; height: sheet.height * 0.28
                    Repeater {
                        model: [0.30, 0.13, 0.08]
                        delegate: Rectangle {
                            required property real modelData
                            required property int index
                            y: parent.height * [0.06, 0.52, 0.80][index]; width: parent.width; height: parent.height * modelData
                            color: WeekLook.mono ? WeekLook.paper : WeekLook.hue(WeekLook.coat).mid; opacity: WeekLook.mono ? 1 : 0.75
                            border.width: WeekLook.mono ? 1 : 0; border.color: WeekLook.ink; antialiasing: true
                        }
                    }
                    Rectangle { x: parent.width * 0.48; width: 7; height: parent.height; color: WeekLook.wall; antialiasing: true }
                }
                Row {
                    spacing: 8
                    Repeater { model: 3; delegate: Rectangle { width: (sheet.width - 36 - 16) / 3; height: sheet.height * 0.13; color: WeekLook.mono ? WeekLook.paper : WeekLook.hue(WeekLook.coat).soft; border.width: 1; border.color: WeekLook.mono ? WeekLook.ink : "transparent"; antialiasing: true } }
                }
            }
        }
        Text { x: sheet.x - 10; width: sheet.width + 16; y: sheet.y + sheet.height + 16; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: qsTr("One page, in your home folder"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Repeater {
            model: [{ icon: "lock", hue: WeekLook.green, title: qsTr("Nothing leaves"), text: qsTr("Made here, read here. Nobody else gets one.", "the weekly report") },
                    { icon: "spark", hue: "#7C3AED", title: qsTr("No AI needed"), text: qsTr("It only helps if you ask him about the report.") },
                    { icon: "clock", hue: WeekLook.brown, title: qsTr("A year of weeks"), text: qsTr("Site names go after 30 days. The counts stay.") }]
            delegate: PlainCard {
                id: fact
                required property var modelData
                Layout.fillWidth: true; Layout.preferredWidth: 100
                Layout.preferredHeight: Math.max(92, words.implicitHeight + 30)
                IconBox { id: box; x: 16; anchors.verticalCenter: parent.verticalCenter; size: 38; path: WeekLook.icons[fact.modelData.icon]; hue: fact.modelData.hue }
                TwoLines { id: words; anchors { left: box.right; leftMargin: 13; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } titleSize: 14.5; textSize: 12.5; title: fact.modelData.title; text: fact.modelData.text }
            }
        }
    }
    link: qsTr("Earlier weeks")
    onLinkClicked: Report.go("weeks")
}
