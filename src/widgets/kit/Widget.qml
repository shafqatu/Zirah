import QtQuick
import Zirah.Ui

// A widget's root (src/widgets/CONTRACT.md): an Item that draws its card
// itself, in the look (background, border, corner, shadow), with the
// widget's content in a Column inside the padding.
//
//     import Zirah.Widgets
//     Widget {
//         title: qsTr("Pomodoro")
//         size: Widget.Small
//         Ring { value: focus.left / focus.length; Label { text: focus.text; big: true } }
//         Countdown { id: focus; length: 25 * 60 }
//         onClicked: focus.toggle()
//     }
//
// bare: no padding, the content fills the card (a photo): give the one
// child width: parent.width and height: parent.height. The shadow is drawn
// outside the Item; whoever shows it leaves room (WidgetWindow: 24 px).
Item {
    id: widget
    enum Size { Small, Medium, Large, Photo }

    property string title: ""
    property int size: Widget.Medium
    // What it reads on this computer (battery, computer, weather, calendar)
    // and where it goes online: the host reads these two lists from the file
    property var reads: []
    property var online: []
    property int padding: 14                // top and bottom
    property int sidePadding: padding + 2   // the sides
    property bool bare: false
    default property alias content: column.data
    signal clicked()

    readonly property var sizes: [[200, 176], [300, 150], [300, 206], [300, 200]]
    implicitWidth: (sizes[size] || sizes[1])[0]
    implicitHeight: (sizes[size] || sizes[1])[1]
    width: implicitWidth
    height: implicitHeight

    LayoutMirroring.enabled: Look.rtl
    LayoutMirroring.childrenInherit: true
    Accessible.role: Accessible.Pane
    Accessible.name: title

    // The soft shadow (no blur without a graphics card: a few faint layers)
    Repeater {
        model: Look.hardShadow ? 0 : 5
        delegate: Rectangle {
            required property int index
            x: -index * 2
            y: 5 + index
            width: widget.width + index * 4
            height: widget.height + index * 2
            radius: Look.radius + index * 2
            color: Qt.rgba(0, 0, 0, Look.softShadow * (5 - index) / 30)
        }
    }
    // The classic looks' and Mono's hard shadow
    Rectangle {
        visible: Look.hardShadow
        x: Look.shadowOffset
        y: Look.shadowOffset
        width: widget.width
        height: widget.height
        color: Look.shadowColor
    }
    Rectangle {
        id: card
        anchors.fill: parent
        radius: Look.radius
        color: Look.card
        gradient: Look.cardStops.length === 2 ? gel : null
        border.width: Look.borderWidth
        border.color: Look.border
        Gradient {
            id: gel
            GradientStop { position: 0; color: Look.cardStops[0] || "transparent" }
            GradientStop { position: 1; color: Look.cardStops[1] || "transparent" }
        }
    }
    Rectangle {
        visible: Look.bevel
        x: Look.borderWidth; y: Look.borderWidth
        width: widget.width - 2 * Look.borderWidth; height: 1
        color: Look.bevelLight
    }
    Rectangle {
        visible: Look.bevel
        x: Look.borderWidth; y: Look.borderWidth
        width: 1; height: widget.height - 2 * Look.borderWidth
        color: Look.bevelLight
    }

    TapHandler {
        onTapped: widget.clicked()
    }

    Item {
        id: inner
        anchors.fill: parent
        anchors.topMargin: widget.bare ? 0 : widget.padding
        anchors.bottomMargin: widget.bare ? 0 : widget.padding
        anchors.leftMargin: widget.bare ? 0 : widget.sidePadding
        anchors.rightMargin: widget.bare ? 0 : widget.sidePadding
        clip: true
        Column {
            id: column
            width: parent.width
            height: widget.bare ? parent.height : implicitHeight
            spacing: 6
            onChildrenChanged: widget._soon()
            onWidthChanged: widget._soon()
        }
    }

    // Right to left: anchors and rows mirror by themselves, but Qt's Column
    // leaves a narrower child at the left. One it left there (x 0, not
    // anchored: an anchored one is elsewhere already) goes to the right edge,
    // and back when the look is left to right again
    property var _moved: []
    property var _watched: []
    function _soon() { Qt.callLater(widget._place) }
    function _place() {
        const kids = column.children
        const moved = []
        for (let i = 0; i < kids.length; ++i) {
            const k = kids[i]
            if (widget._watched.indexOf(k) < 0) {
                widget._watched.push(k)
                k.widthChanged.connect(widget._soon)
            }
            const was = widget._moved.indexOf(k) >= 0
            if (!was && k.x !== 0) continue
            if (Look.rtl && k.width < column.width) {
                k.x = column.width - k.width
                moved.push(k)
            } else if (was) {
                k.x = 0
            }
        }
        widget._moved = moved
    }
    Connections {
        target: Look
        function onRtlChanged() { widget._soon() }
    }
    Component.onCompleted: _soon()
}
