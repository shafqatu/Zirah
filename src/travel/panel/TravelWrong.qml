import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Four things people ask, answered before they go (board TravelHome, "If
// something goes wrong").
Column {
    id: view
    property var page
    spacing: 14
    readonly property string place: Travel.trip.place || ""
    Item {
        width: parent.width; height: 126
        Column {
            anchors { left: parent.left; leftMargin: 2; right: prof.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
            spacing: 3
            Line { width: parent.width; text: qsTr("If something goes wrong"); size: 22; font.weight: Font.Bold }
            Line { width: parent.width; text: qsTr("Better to know it before you go."); soft: true }
        }
        Professor { id: prof; anchors { right: parent.right; rightMargin: 4; bottom: parent.bottom; bottomMargin: -15 } width: 124; height: 124; move: "reads" }
    }
    Grid {
        id: grid
        width: parent.width
        columns: width > 620 ? 2 : 1
        spacing: 14
        Repeater {
            id: cards
            model: [{ id: "gone", hue: "#DC2626", title: qsTr("The computer is lost or taken"), text: view.place ? qsTr("Nothing that stayed home was on it. Any computer with Zirah opens “%1” with the trip password.").arg(view.place) : qsTr("Nothing that stayed home was on it. Any computer with Zirah opens the trip’s drive with the trip password.") },
                    { id: "drive", hue: "#B45309", title: view.place ? qsTr("“%1” breaks").arg(view.place) : qsTr("The trip’s drive breaks"), text: qsTr("Your backup has the same files. If you have no backup, Zirah says so before it seals, and offers a second drive.") },
                    { id: "key", hue: "#7C3AED", title: qsTr("The trip password is forgotten"), text: qsTr("Then nobody opens it, and that includes Zirah. That’s what the paper in the drawer is for.") },
                    { id: "ask", hue: "#0F766E", title: qsTr("Someone asks to look inside"), text: qsTr("You can open the computer and tell the truth: the rest is at home. Zirah hides nothing and never lies for you.") }]
            PlainCard {
                id: card
                required property var modelData
                required property int index
                readonly property real natural: sky.height + words.height + 40
                // (as high as the one beside it)
                readonly property var beside: grid.columns === 2 && cards.count === 4 ? cards.itemAt(index % 2 ? index - 1 : index + 1) : null
                readonly property var h: VirusLook.hue(modelData.hue)
                readonly property color fill: VirusLook.mono ? VirusLook.ink : VirusLook.dk || VirusLook.classic ? h.mid : modelData.hue
                readonly property color deep: VirusLook.mono ? VirusLook.ink : h.ink
                readonly property color line: TravelLook.art.line
                readonly property color paper: TravelLook.art.paper
                width: (grid.width - (grid.columns - 1) * 14) / grid.columns
                height: Math.max(natural, beside ? beside.natural : 0)
                TopRound {
                    id: sky
                    x: 1; y: 1; width: parent.width - 2; height: 132
                    radius: Math.max(0, VirusLook.cardR - 1)
                    color: card.h.soft
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: VirusLook.line }
                    VirusArt {
                        property bool upright: true      // (the ticks)
                        anchors.centerIn: parent; width: 152; height: 120; vw: 144; vh: 118
                        Item {
                            visible: card.modelData.id === "gone"
                            VirusPath { d: "M30 22h84v54H30z M18 84h108l8 12H10z"; stroke: card.deep; line: 3; dash: [2, 2] }
                            VirusPath { d: "M62 42a10 10 0 1 1 14 9c-3 1.5-4 3-4 6"; stroke: card.fill; line: 5 }
                            VirusPath { d: "M68.8 66a3.2 3.2 0 1 0 6.4 0a3.2 3.2 0 1 0 -6.4 0z"; fill: card.fill }
                        }
                        Item {
                            visible: card.modelData.id === "drive"
                            VirusPath { d: "M14 26h52v68H14z"; fill: card.paper; stroke: card.line; line: 2.4 }
                            VirusPath { d: "M38 26l-8 22 14 10-9 18 5 18"; stroke: card.fill; line: 3.4 }
                            VirusPath { d: "M84 26h46v68H84z"; fill: card.fill; stroke: card.line; line: 2.4 }
                            VirusPath { d: "M96 60l8 8 15-16"; stroke: VirusLook.mono ? VirusLook.paper : "#FFFFFF"; line: 5 }
                        }
                        Item {
                            visible: card.modelData.id === "key"
                            width: 144; height: 118
                            Item {
                                width: 144; height: 118
                                transform: Rotation { origin.x: 72; origin.y: 58; angle: -4 }
                                VirusPath { d: "M28 18h72l16 16v64H28z"; fill: card.paper; stroke: card.line; line: 2.4 }
                                VirusPath { d: "M42 46h52 M42 58h38"; stroke: card.deep; line: 4 }
                            }
                            VirusPath { d: "M47 80a9 9 0 1 0 18 0a9 9 0 1 0 -18 0z M65 80h34 M90 80v9 M98 80v7"; stroke: card.fill; line: 5 }
                        }
                        Item {
                            visible: card.modelData.id === "ask"
                            VirusPath { d: "M12 20h78v44H48L32 80V64H12z"; fill: card.paper; stroke: card.line; line: 2.4 }
                            VirusPath { d: "M26 36h48 M26 48h30"; stroke: card.deep; line: 4 }
                            VirusPath { d: "M70 72h62v30h-10l-10 12v-12H70z"; fill: card.fill; stroke: card.line; line: 2.4 }
                            VirusPath { d: "M86 88l6 6 14-13"; stroke: VirusLook.mono ? VirusLook.paper : "#FFFFFF"; line: 4.5 }
                        }
                    }
                }
                Column {
                    id: words
                    anchors { left: parent.left; right: parent.right; leftMargin: 20; rightMargin: 20; top: sky.bottom; topMargin: 20 }
                    spacing: 6
                    Line { width: parent.width; text: card.modelData.title; size: 16; font.weight: Font.Bold }
                    Line { width: parent.width; text: card.modelData.text; soft: true; lineHeight: 1.2 }
                }
            }
        }
    }
    Line { x: 2; width: parent.width - 4; size: 12.5; soft: true; text: qsTr("Rules about searches differ from country to country. This isn’t legal advice: Zirah isn’t a lawyer. It keeps to one rule: what isn’t there isn’t there, and it says so.") }
}
