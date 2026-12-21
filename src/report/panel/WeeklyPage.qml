import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel

// Control Panel › Notifications › The professor's weekly report (src/report;
// canvas board WeeklyReportAround, "What's in it"): how often he writes, the six
// parts with a switch each, and what's never in it.
Column {
    id: page
    property var host
    spacing: 12
    readonly property bool never: Weekly.when === "never"
    // The page's own name and way back, in the header every page has
    readonly property var headerItem: ({ id: "notifications", bg: "#FFE4E6", fg: "#BE123C", d: "M6 16V11a6 6 0 0 1 12 0v5l2 2H4z M10 20a2 2 0 0 0 4 0",
                                         crumb: qsTr("Personal › Notifications"), back: () => page.host.open("notifications"),
                                         label: qsTr("The professor’s weekly report"), long: qsTr("A short note about last week. Made on this computer, for you only.") })
    property Component headerTools: Component {
        PushButton { height: 30; text: Weekly.latest !== "" ? qsTr("Show me last week’s") : qsTr("How he counts"); onClicked: Weekly.open("app:org.zirah.WeeklyReport" + (Weekly.latest !== "" ? "" : " --how")) }
    }

    HeroCard {
        width: parent.width
        height: Math.max(128, often.y + often.height + 18)
        hue: WeekLook.coat
        Professor { id: prof; x: 20; anchors.bottom: parent.bottom; anchors.bottomMargin: -1; width: 118; height: 118; move: "watch" }
        Text { id: title; x: prof.x + prof.width + 20; y: 18; width: parent.width - x - 18; wrapMode: Text.Wrap; text: qsTr("Mondays, the first time you sign in"); color: WeekLook.heroInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold }
        Text {
            id: sub
            x: title.x; anchors.top: title.bottom; anchors.topMargin: 2; width: title.width; wrapMode: Text.Wrap
            text: page.never ? qsTr("Nothing is counted for the report now. The weeks you have stay until they’re a year old.")
                : Weekly.latest === "" ? qsTr("The first report comes on %1, after one whole week.", "a date").arg(Weekly.firstDay)
                : qsTr("Four lines at the top right. The whole report if you want it.")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Segmented {
            id: often
            x: title.x; anchors.top: sub.bottom; anchors.topMargin: 10
            fontSize: 12.5; itemHeight: 28
            options: [{ value: "every", label: qsTr("Every week") }, { value: "new", label: qsTr("Only when something’s new") }, { value: "never", label: qsTr("Never") }]
            current: Weekly.when
            onPicked: (v) => Weekly.when = v
        }
    }

    Grid {
        id: grid
        width: parent.width
        columns: width > 560 ? 2 : 1
        spacing: 10
        readonly property var parts: [
            { id: "went", hue: "#2563EB", title: qsTr("Where your apps went"), text: qsTr("Companies and countries, and what’s new"), a: "M8 10C28 10 36 14 56 14V22C36 22 28 22 8 22z M8 29C28 29 36 33 56 33V36C36 36 28 33 8 33z", b: "M32 4v5 M32 24v4 M32 37v5" },
            { id: "stopped", hue: "#DC2626", title: qsTr("What was stopped"), text: qsTr("Trackers, ads, and places you blocked"), a: "M40 4h7v38h-7z", b: "M8 12h26 M8 23h26 M8 34h26 M30 8l4 4-4 4 M30 19l4 4-4 4 M30 30l4 4-4 4" },
            { id: "used", hue: "#DB2777", title: qsTr("Camera, microphone, screen"), text: qsTr("Which app, which day, how long"), a: "M12 14a2 2 0 1 0 4 0a2 2 0 1 0 -4 0z M24 14a2 2 0 1 0 4 0a2 2 0 1 0 -4 0z M31 14a7 7 0 1 0 14 0a7 7 0 1 0 -14 0z M48 14a2 2 0 1 0 4 0a2 2 0 1 0 -4 0z M12 32a2 2 0 1 0 4 0a2 2 0 1 0 -4 0z M21 32a5 5 0 1 0 10 0a5 5 0 1 0 -10 0z M31 32a7 7 0 1 0 14 0a7 7 0 1 0 -14 0z M48 32a2 2 0 1 0 4 0a2 2 0 1 0 -4 0z", b: "M6 23h52" },
            { id: "updates", hue: "#0F766E", title: qsTr("Updates"), text: qsTr("What changed, and if anything went back"), a: "M27 23a5 5 0 1 0 10 0a5 5 0 1 0 -10 0z", b: "M46 23a14 14 0 1 1-4-9.8 M46 6v8h-8" },
            { id: "files", hue: "#B45309", title: qsTr("Your files"), text: qsTr("Backups and older versions"), a: "M8 8h10v10h-10z M21 8h10v10h-10z M34 8h10v10h-10z M8 24h10v10h-10z M21 24h10v10h-10z", b: "M47 8h10v10h-10z M34 24h10v10h-10z" },
            { id: "computer", hue: "#64748B", title: qsTr("The computer"), text: qsTr("Space, disk health, apps that stopped"), a: "M14 33A18 18 0 0 1 26 16.1L29 22A12 12 0 0 0 20.5 33z", b: "M14 33a18 18 0 0 1 36 0z M32 33l8-9" }]
        Repeater {
            model: grid.parts
            delegate: PlainCard {
                id: part
                required property var modelData
                readonly property bool on: Weekly.parts.includes(modelData.id)
                readonly property var h: WeekLook.hue(modelData.hue)
                width: (grid.width - (grid.columns - 1) * 10) / grid.columns
                height: Math.max(84, words.implicitHeight + 28)
                opacity: page.never ? 0.55 : 1
                Rectangle {
                    id: art
                    x: 13; anchors.verticalCenter: parent.verticalCenter
                    width: 76; height: 58
                    radius: WeekLook.square ? 0 : 7
                    color: WeekLook.mono ? WeekLook.paper : part.h.soft
                    border.width: WeekLook.mono ? 1 : 0; border.color: WeekLook.ink
                    opacity: part.on ? 1 : 0.45
                    Shape {
                        anchors.centerIn: parent; width: 64; height: 46
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath { strokeColor: "transparent"; strokeWidth: -1; fillColor: WeekLook.mono ? WeekLook.ink : WeekLook.dk || WeekLook.classic ? part.h.mid : part.modelData.hue; PathSvg { path: part.modelData.a } }
                        ShapePath { strokeColor: WeekLook.mono ? WeekLook.ink : part.h.ink; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: part.modelData.b } }
                    }
                }
                TwoLines { id: words; anchors { left: art.right; leftMargin: 13; right: flip.left; rightMargin: 10; verticalCenter: parent.verticalCenter } spacing: 1; titleSize: 13; textSize: 12; title: part.modelData.title; text: part.modelData.text }
                Toggle {
                    id: flip
                    anchors { right: parent.right; rightMargin: 13; verticalCenter: parent.verticalCenter }
                    name: part.modelData.title
                    enabled: !page.never
                    checked: part.on
                    onToggled: (on) => Weekly.setPart(part.modelData.id, on)
                }
            }
        }
    }
    Text { x: 2; width: parent.width - 4; wrapMode: Text.Wrap; text: qsTr("Turn one off and it isn’t counted for the report at all."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }

    PlainCard {
        width: parent.width
        height: list.y + list.height + 15
        Row {
            x: 16; y: 13; spacing: 8
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 17; lineWidth: 2; color: Theme.c.text; path: "M3 3l18 18 M10.6 6.1A9.8 9.8 0 0 1 12 6c5 0 8.5 4 9.5 6a15 15 0 0 1-2.6 3.4 M6.5 7.6A14.6 14.6 0 0 0 2.5 12c1 2 4.5 6 9.5 6a9.7 9.7 0 0 0 4-.9 M9.9 9.9a3 3 0 0 0 4.2 4.2" }
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Never in it", "the weekly report"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
        }
        Grid {
            id: list
            x: 16; y: 44; width: parent.width - 32
            columns: width > 520 ? 2 : 1
            rowSpacing: 9; columnSpacing: 18
            Repeater {
                model: [qsTr("Sites you opened in a browser"), qsTr("What you wrote, typed or said"), qsTr("How long you worked or played"), qsTr("What others on this computer did")]
                delegate: Item {
                    required property string modelData
                    width: (list.width - (list.columns - 1) * 18) / list.columns; height: line.implicitHeight
                    PathIcon { y: 2; size: 13; lineWidth: 2.8; path: WeekLook.icons.cross; color: WeekLook.noInk }
                    Text { id: line; x: 22; width: parent.width - x; wrapMode: Text.Wrap; text: modelData; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                }
            }
        }
    }

    // What was called fine, and the way to hear about it again
    PlainCard {
        visible: Weekly.fine.length > 0
        width: parent.width
        height: fine.y + fine.height + 12
        Text { x: 16; y: 12; text: qsTr("You said these are fine"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
        Column {
            id: fine
            x: 16; y: 38; width: parent.width - 32
            spacing: 6
            Repeater {
                model: Weekly.fine
                delegate: Item {
                    id: row
                    required property var modelData
                    width: fine.width; height: 28
                    Text { anchors { left: parent.left; right: again.left; rightMargin: 12; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: row.modelData.name; textFormat: Text.PlainText; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                    LinkText { id: again; anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: qsTr("Tell me about it again"); onClicked: Weekly.setFine(row.modelData.id, row.modelData.name, false) }
                }
            }
        }
    }
}
