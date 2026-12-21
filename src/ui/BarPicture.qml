import QtQuick

// A picture of one top-bar item (BarItems.qml): its line icon, and words
// when it has them (the app's name, the time). For arranging the bar, where
// an item that shows nothing now still needs a place to hold (ArrangeBar.qml),
// for the shelf of what isn't on the bar, and for Control Panel's drawing of
// the bar. The lights that come and go are three small signs.
Item {
    id: pic
    property string item: ""
    property var sz: ({ cap: 26, font: 13, icon: 18 })
    property color ink: Theme.t.barText
    property string text: ""
    property bool faint: false
    readonly property var t: Theme.t
    implicitWidth: row.implicitWidth + 12
    implicitHeight: sz.cap
    opacity: faint ? 0.5 : 1
    Accessible.ignored: true

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 4
        PathIcon {
            visible: pic.item !== "lights"
            anchors.verticalCenter: parent.verticalCenter
            size: pic.sz.icon - 1
            color: pic.ink
            lineWidth: 1.9
            path: BarItems.icons[pic.item] || ""
        }
        Repeater {
            model: pic.item === "lights" ? ["music", "timer", "phone"] : []
            delegate: PathIcon {
                required property string modelData
                anchors.verticalCenter: parent.verticalCenter
                size: pic.sz.icon - 5
                color: pic.ink
                lineWidth: 2
                path: BarItems.icons[modelData]
            }
        }
        Text {
            visible: pic.text !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: pic.text
            color: pic.ink
            font.family: pic.t.font; font.pixelSize: Theme.fs(pic.sz.font); font.weight: Font.DemiBold
        }
    }
}
