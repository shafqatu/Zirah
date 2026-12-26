import QtQuick
import Zirah.Ui
import Zirah.Shell

// The small suitcase in the top bar while something waits at home (board
// TravelHome, "On the trip"). It can be hidden (its card, or Control Panel ›
// Travel). A crowded bar keeps the suitcase without its word.
Item {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    property bool compact: false
    signal act(string action)
    readonly property bool here: Travel.away && !Travel.trip.hidden
    // In full, also while compact: the bar fits its items by it
    readonly property real fullWidth: here ? Math.ceil(full.advanceWidth) + 20 + 20 : 0
    TextMetrics { id: full; text: qsTr("Travelling"); font: words.font }
    // (and the suitcase alone, as the bar's level 2 and tighter show it)
    readonly property real compactWidth: here ? suitcase.width + 20 : 0
    visible: here
    width: here ? inner.implicitWidth + 20 : 0
    height: sz.cap
    Accessible.role: Accessible.Button
    Accessible.name: Travel.trip.backText ? qsTr("Travelling, back on %1").arg(Travel.trip.backText) : qsTr("Travelling")
    Accessible.onPressAction: light.act("travel")
    Rectangle {
        anchors.fill: parent
        radius: VirusLook.square ? 0 : 10
        color: VirusLook.mono ? Theme.t.barSolid : TravelLook.bag.soft
        border.width: VirusLook.mono || VirusLook.classic ? 1 : 0
        border.color: VirusLook.mono ? Theme.t.barText : TravelLook.bag.line
        Rectangle { visible: area.containsMouse || Shell.openPanel === "travel"; anchors.fill: parent; radius: parent.radius; color: Qt.alpha(TravelLook.bagInk, 0.12) }
    }
    Row {
        id: inner
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        PathIcon { id: suitcase; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.1; path: TravelLook.icons.bag; color: TravelLook.bagInk }
        Text {
            id: words
            visible: !light.compact
            anchors.verticalCenter: parent.verticalCenter
            text: full.text
            color: TravelLook.bagInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.DemiBold
        }
    }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: light.act("travel") }
    // Its tip (in the strip under the bar): travelling, and the day back
    HoverTip { target: light; hovered: area.containsMouse && Shell.openPanel !== "travel"; text: light.Accessible.name }
}
