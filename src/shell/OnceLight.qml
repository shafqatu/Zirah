import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// "Just this once · 2" in the top bar: how many throwaway lockers are open
// (once.h; the boards OnceOpen and OnceKinds), with their hourglass and their
// dashed edge, as on their windows. Hidden when there are none. A click opens
// their list (OnceList.qml). A crowded bar keeps the hourglass and the count.
Item {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    property bool compact: false
    signal act(string action)
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: Theme.c.square
    readonly property bool dark: t.dark === true
    readonly property int count: Once.ids.length
    readonly property string number: Say.digits(String(count))
    readonly property color ink: mono ? t.barText : dark ? "#BFDBFE" : Qt.tint(t.accent, Qt.alpha("#0F172A", 0.3))
    readonly property color fill: mono ? t.barSolid : dark ? Qt.rgba(0.376, 0.647, 0.98, 0.18) : Qt.alpha(t.accent, 0.14)
    readonly property color edge: mono ? t.barText : dark ? Qt.rgba(0.376, 0.647, 0.98, 0.6) : Qt.alpha(t.accent, 0.55)
    // In full, also while compact: the bar fits its items by it, and mustn't feed that back on itself
    readonly property real fullWidth: count > 0 ? Math.ceil(full.advanceWidth) + 19 + 20 : 0
    TextMetrics { id: full; text: qsTr("Just this once · %1").arg(light.number); font: words.font }
    // (and with only the count, as the bar's level 2 and tighter show it)
    readonly property real compactWidth: count > 0 ? Math.ceil(countOnly.advanceWidth) + 19 + 20 : 0
    TextMetrics { id: countOnly; text: light.number; font: words.font }
    visible: count > 0
    width: visible ? inner.implicitWidth + 20 : 0
    height: sz.cap
    Accessible.role: Accessible.Button
    Accessible.name: count === 1 ? qsTr("Just this once: 1 open") : qsTr("Just this once: %n open", "", count)

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: light.fill; strokeColor: light.edge
            strokeWidth: 1; strokeStyle: ShapePath.DashLine; dashPattern: [3, 2.4]
            PathRectangle { x: 0.5; y: 0.5; width: Math.max(1, light.width - 1); height: light.height - 1; radius: light.square ? 0 : 10 }
        }
    }
    Rectangle {
        visible: area.containsMouse || Shell.openPanel === "once"
        anchors.fill: parent
        radius: light.square ? 0 : 10
        color: Qt.alpha(light.ink, 0.12)
    }
    Row {
        id: inner
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        PathIcon {
            anchors.verticalCenter: parent.verticalCenter
            size: 13; lineWidth: 2.2
            path: "M7 3h10 M7 21h10 M8 3c0 4.5 8 4.5 8 9s-8 4.5-8 9 M16 3c0 4.5-8 4.5-8 9s8 4.5 8 9"
            color: light.ink
        }
        Text {
            id: words
            anchors.verticalCenter: parent.verticalCenter
            text: light.compact ? light.number : full.text
            color: light.ink
            font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.DemiBold
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: light.act("once")
    }
    HoverTip { target: area; hovered: area.containsMouse; text: light.Accessible.name }
}
