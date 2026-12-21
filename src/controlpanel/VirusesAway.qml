import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Security Center › Viruses › Locked away (the canvas board VirusAround): the
// known viruses someone sealed, each with the days it's still kept, and what
// to do when the list was wrong.
Column {
    id: away
    property var pageView                    // VirusesPage
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool wide: width / Theme.textScale > 620
    spacing: 14
    NetHead {
        page: away.pageView ? away.pageView.page : null
        crumbs: [{ label: qsTr("Security Center"), view: "" }, { label: qsTr("Viruses"), view: "viruses" }]
        title: qsTr("Locked away")
        sub: ""
    }
    HeroCard {
        width: parent.width
        height: Math.max(safe.height, says.implicitHeight) + 36
        VirusArt {
            id: safe
            x: 22; anchors.verticalCenter: parent.verticalCenter
            width: Math.min(504, parent.width * (away.wide ? 0.64 : 0.5)); height: width * 160 / 504
            vw: 504; vh: 160
            readonly property var a: VirusLook.art
            VirusPath { d: "M4 6h496v148H4z"; fill: safe.a.metal; stroke: safe.a.line; line: 3 }
            Repeater {
                model: 3
                delegate: Item {
                    id: cell
                    required property int index
                    // As many are drawn in it as there are, up to three
                    readonly property bool full: index < Viruses.away.length
                    x: 18 + index * 159; y: 18
                    VirusPath { d: "M0 0h150v124H0z"; fill: safe.a.paper; stroke: safe.a.line; line: 2.6 }
                    VirusPath { d: "M10 10h130v104H10z"; fill: safe.a.vSoft; stroke: safe.a.line; line: 1.6 }
                    VirusPage { visible: cell.full; x: 28; y: 28; foot: safe.a.f[[3, 1, 0][cell.index]] }
                    VirusBug { visible: cell.full; cx: 106; cy: 74; size: 0.86 }
                    VirusPath { visible: !cell.full; d: "M50 44h50v36h-50z"; stroke: safe.a.line; line: 2; dash: [2.5, 2.5]; opacity: 0.55 }
                }
            }
        }
        Column {
            id: says
            anchors { left: safe.right; leftMargin: 24; right: parent.right; rightMargin: 22; verticalCenter: parent.verticalCenter }
            spacing: 8
            Text { width: parent.width; wrapMode: Text.Wrap; text: Viruses.away.length === 0 ? qsTr("Nothing is locked away") : qsTr("Nobody can open these"); color: VirusLook.vInk; font.family: away.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold }
            Text { width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.25; text: Viruses.away.length === 0 ? qsTr("A known virus you lock away is kept here for 30 days, in case the list was wrong.") : qsTr("Not you, and not a program. They’re scrambled, and deleted after 30 days."); color: away.c.text; font.family: away.t.font; font.pixelSize: Theme.fs(13) }
        }
    }
    Card {
        visible: Viruses.away.length > 0
        width: parent.width
        Repeater {
            model: Viruses.away
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                width: parent.width
                height: away.wide ? Math.max(76, words.implicitHeight + 28) : words.implicitHeight + buttons.height + 44
                Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: away.c.divider }
                IconBox { id: bug; x: 16; y: away.wide ? (parent.height - height) / 2 : 14; size: 38; path: VirusLook.icons.bug; hue: VirusLook.red }
                TwoLines { id: words; x: 68; y: away.wide ? (parent.height - height) / 2 : 14; width: (away.wide ? left.x - 14 : parent.width - 16) - x; one: away.wide; middle: true; titleSize: 13.5; textSize: 12; title: row.modelData.name; text: row.modelData.line }
                Column {
                    id: left
                    x: away.wide ? buttons.x - width - 14 : 68
                    y: away.wide ? (parent.height - height) / 2 : buttons.y + (buttons.height - height) / 2
                    width: away.wide ? 150 : Math.max(60, buttons.x - 82)
                    spacing: 5
                    Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.leftLine; color: away.c.muted; font.family: away.t.font; font.pixelSize: Theme.fs(12) }
                    ProgressLine { width: parent.width; height: 7; name: row.modelData.leftLine; value: row.modelData.part }
                }
                Row {
                    id: buttons
                    anchors { right: parent.right; rightMargin: 16 }
                    y: away.wide ? (parent.height - height) / 2 : parent.height - height - 14
                    spacing: 10
                    PushButton {
                        height: 30; text: qsTr("Put back…"); enabled: !Viruses.busy
                        onClicked: away.pageView.host.confirm.ask(qsTr("Put “%1” back?").arg(row.modelData.name), qsTr("It’s on the list of known viruses. Put it back only if you’re sure the list is wrong. It asks for your password, and lets this one file through from then on."), qsTr("Put back"), () => Viruses.putBack(row.modelData.id))
                    }
                    PushButton {
                        height: 30; text: qsTr("Delete now"); enabled: !Viruses.busy
                        onClicked: away.pageView.host.confirm.ask(qsTr("Delete “%1” now?").arg(row.modelData.name), qsTr("It can’t come back after that."), qsTr("Delete"), () => Viruses.deleteNow(row.modelData.id))
                    }
                }
            }
        }
    }
    PlainCard {
        width: parent.width
        height: Math.max(196, steps.implicitHeight + 44)
        Professor { id: prof; x: 20; anchors.bottom: parent.bottom; anchors.bottomMargin: 1; width: 168; height: 168; move: "thinking" }
        Column {
            id: steps
            anchors { left: prof.right; leftMargin: 20; right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
            spacing: 11
            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Lists are wrong sometimes"); color: away.c.text; font.family: away.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
            Repeater {
                model: [qsTr("Check it again tomorrow. Mistakes in the list are often put right quickly."), qsTr("Ask whoever made the program. They want to know."),
                        qsTr("Sure it’s fine? “Put back” asks for your password, and lets this one file through.")]
                delegate: Item {
                    required property string modelData
                    required property int index
                    width: steps.width; height: Math.max(24, stepWords.implicitHeight)
                    Rectangle {
                        width: 24; height: 24; radius: VirusLook.square ? 0 : 12; color: VirusLook.vFill
                        Text { anchors.centerIn: parent; text: index + 1; color: VirusLook.mono ? VirusLook.paper : "#FFFFFF"; font.family: away.t.font; font.pixelSize: 12; font.weight: Font.Bold }
                    }
                    Text { id: stepWords; x: 35; width: parent.width - 35; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap; text: modelData; color: away.c.text; font.family: away.t.font; font.pixelSize: Theme.fs(13) }
                }
            }
        }
    }
}
