import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// "Your trip": nothing packed, away, or home with the drive's copy kept.
Column {
    id: view
    property var page
    spacing: 14
    readonly property var trip: Travel.trip
    readonly property bool away: Travel.away
    readonly property bool home: trip.phase === "home"
    HeroCard {
        width: parent.width
        height: Math.max(176, said.implicitHeight + 36)
        hue: view.away ? TravelLook.leather : TravelLook.house
        Column {
            id: said
            anchors { left: parent.left; leftMargin: 26; right: art.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
            spacing: 5
            Line { width: parent.width; size: 22; font.weight: Font.Bold; color: view.away ? TravelLook.bagInk : TravelLook.homeInk; text: view.away ? qsTr("Away since %1").arg(view.trip.leftText || "") : view.home ? qsTr("You’re home again") : qsTr("Take only what the trip needs") }
            Line {
                width: parent.width; size: 13; lineHeight: 1.2
                text: view.away ? (view.trip.backText ? qsTr("Back on %1. What stayed home waits on “%2”, sealed.").arg(view.trip.backText).arg(view.trip.place || "") : qsTr("What stayed home waits on “%1”, sealed.").arg(view.trip.place || ""))
                    : view.home ? (view.trip.placeKind === "drive" ? qsTr("“%1” keeps its sealed copy until %2.").arg(view.trip.place || "").arg(view.trip.keepText || "") : qsTr("The sealed copy stays on “%1”.").arg(view.trip.place || ""))
                    : qsTr("The rest is sealed and waits on a drive at home. What isn’t on this computer can’t be lost, copied or looked through.")
            }
            Item { width: 1; height: 5 }
            Flow {
                width: parent.width; spacing: 8
                PushButton { visible: view.away; height: 32; primary: true; text: qsTr("I’m home…"); onClicked: Travel.openWindow(["--unpack"]) }
                PushButton { visible: view.away; height: 32; text: qsTr("Show the travel pass"); onClicked: Travel.openWindow([]) }
                PushButton { visible: view.home; height: 32; text: qsTr("What came back…"); onClicked: Travel.openWindow([]) }
                PushButton { visible: !view.away && !view.home; height: 32; primary: true; icon: TravelLook.icons.bag; text: view.trip.phase === "packing" ? qsTr("Go on packing…") : qsTr("Pack for a trip…"); onClicked: Travel.openWindow(view.trip.phase === "packing" ? [] : ["--pack"]) }
                PushButton { visible: !view.away; height: 32; text: qsTr("Unpack a trip’s drive here…"); onClicked: Travel.openWindow(["--copy"]) }
            }
        }
        HomeArt { id: art; anchors { right: parent.right; rightMargin: 24; bottom: parent.bottom } width: Math.min(264, parent.width * 0.34); height: width * 196 / 300 }
    }
    // What's at home, as in the top bar's suitcase
    PlainCard {
        visible: view.away
        width: parent.width; height: rows.height
        Column {
            id: rows
            width: parent.width
            Repeater {
                model: [{ d: VirusLook.icons.folder, hue: TravelLook.house, title: TravelLook.folders(view.trip.folders || 0), text: Travel.sizeText(view.trip.bytes || 0) },
                        { d: TravelLook.icons.key, hue: "#15803D", title: TravelLook.passwords(view.trip.passwordsHome || 0), text: TravelLook.here(view.trip.passwordsHere || 0) },
                        { d: VirusLook.icons.people, hue: "#0891B2", title: TravelLook.accounts((view.trip.accounts || []).length), text: (view.trip.accounts || []).join(", "), none: !(view.trip.accounts || []).length }].filter((r) => !r.none)
                Item {
                    id: row
                    required property var modelData
                    required property int index
                    width: rows.width; height: 52
                    Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: VirusLook.line }
                    IconBox { id: ib; x: 16; anchors.verticalCenter: parent.verticalCenter; size: 30; path: row.modelData.d; hue: row.modelData.hue }
                    Line { anchors { left: ib.right; leftMargin: 14; verticalCenter: parent.verticalCenter } text: row.modelData.title; size: 13.5; strong: true }
                    Line { anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } width: Math.min(implicitWidth, parent.width / 2); text: row.modelData.text; size: 12.5; soft: true; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                }
            }
        }
    }
    PlainCard {
        visible: view.away
        width: parent.width; height: Math.max(40, sign.implicitHeight) + 28
        TwoLines { id: sign; anchors { left: parent.left; leftMargin: 18; right: flip.left; rightMargin: 14; verticalCenter: parent.verticalCenter } title: qsTr("The suitcase in the top bar"); text: qsTr("It says you’re travelling. Hide it, and this page still shows it."); titleSize: 13.5; textSize: 12.5 }
        Toggle { id: flip; anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } name: qsTr("The suitcase in the top bar"); checked: !view.trip.hidden; onToggled: (on) => Travel.setHidden(!on) }
    }
    // Before a trip: how it goes, in four steps
    Grid {
        id: how
        visible: !view.away && !view.home
        width: parent.width
        columns: width > 620 ? 4 : 2
        spacing: 12
        Repeater {
            model: [{ d: TravelLook.icons.bag, hue: TravelLook.leather, title: qsTr("Choose what comes"), text: qsTr("Folders and accounts. Only the passwords you mark.") },
                    { d: TravelLook.icons.drive, hue: TravelLook.house, title: qsTr("The rest is sealed"), text: qsTr("Read back and compared, before anything leaves this computer.") },
                    { d: VirusLook.icons.lock, hue: "#7C3AED", title: qsTr("Stricter on the way"), text: qsTr("Six locks, until you’re back.") },
                    { d: TravelLook.icons.home, hue: "#15803D", title: qsTr("Home, and unpacked"), text: qsTr("Everything where it was. The drive keeps its copy 30 days.") }]
            PlainCard {
                id: step
                required property var modelData
                width: (how.width - (how.columns - 1) * 12) / how.columns
                height: 150
                IconBox { id: bi; x: 16; y: 16; size: 38; path: step.modelData.d; hue: step.modelData.hue }
                TwoLines { anchors { left: parent.left; right: parent.right; leftMargin: 16; rightMargin: 14; top: bi.bottom; topMargin: 12 } title: step.modelData.title; text: step.modelData.text; titleSize: 13.5; textSize: 12 }
            }
        }
    }
}
