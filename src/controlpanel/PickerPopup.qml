import QtQuick
import Zirah.Ui

// A searchable list to pick one thing from (a font, an app), over the
// page. Long lists don't fit in a menu.
Item {
    id: picker
    anchors.fill: parent
    visible: false
    z: 90
    property string title: ""
    property var options: []            // [{ value, label, sub?, family? }]
    property var current
    property bool previewFonts: false   // draw each label in the font it names
    property var callback: null
    property string filter: ""
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    // Like the menus: classic themes and Gel highlight in the selection colour
    readonly property bool solidSel: ["unix", "gray", "mono", "gel"].indexOf(t.style) >= 0
    readonly property color selFill: solidSel ? t.cSelBg : t.hover
    readonly property color selInk: solidSel ? t.cSelText : t.text
    readonly property var shown: {
        const f = filter.trim().toLowerCase()
        // The line below counts too: "Chinese" finds 中文 (中国), whose label is in its own script
        return f ? options.filter(o => o.label.toLowerCase().indexOf(f) >= 0 || String(o.sub || "").toLowerCase().indexOf(f) >= 0) : options
    }

    function open(titleText, list, currentValue, onPicked, fonts) {
        title = titleText
        options = list
        current = currentValue
        callback = onPicked
        previewFonts = !!fonts
        filter = ""
        search.text = ""
        visible = true
        search.input.forceActiveFocus()
        const i = list.findIndex(o => o.value === currentValue)
        listView.positionViewAtIndex(Math.max(0, i), ListView.Center)
    }
    function close() { visible = false; callback = null }
    function choose(value) {
        const cb = callback
        close()
        if (cb) cb(value)
    }

    Rectangle { anchors.fill: parent; color: picker.t.ovBg; MouseArea { anchors.fill: parent; onClicked: picker.close() } }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(440, parent.width - 60)
        height: Math.min(520, parent.height - 60)
        MouseArea { anchors.fill: parent }   // clicks on the card stay on it
        Keys.onEscapePressed: picker.close()

        Text {
            id: heading
            x: 16; y: 14
            width: parent.width - 32
            text: picker.title
            elide: Text.ElideRight
            color: picker.t.text
            font.family: picker.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        }
        Field {
            id: search
            x: 16; anchors.top: heading.bottom; anchors.topMargin: 10
            width: parent.width - 32
            placeholder: qsTr("Search")
            onEdited: picker.filter = text
            onAccepted: if (picker.shown.length) picker.choose(picker.shown[Math.max(0, listView.currentIndex)].value)
            Keys.onDownPressed: listView.incrementCurrentIndex()
            Keys.onUpPressed: listView.decrementCurrentIndex()
            Keys.onEscapePressed: picker.close()
        }
        ListView {
            id: listView
            x: 8; anchors.top: search.bottom; anchors.topMargin: 8
            width: parent.width - 16
            anchors.bottom: parent.bottom; anchors.bottomMargin: 8
            clip: true
            model: picker.shown
            currentIndex: 0
            boundsBehavior: Flickable.StopAtBounds
            delegate: Rectangle {
                id: option
                required property var modelData
                required property int index
                readonly property bool on: modelData.value === picker.current
                width: listView.width
                height: Math.max(34, label.implicitHeight + (sub.visible ? sub.implicitHeight : 0) + 12)
                radius: picker.c.square ? 0 : 6
                color: ListView.isCurrentItem || mouse.containsMouse ? picker.selFill : "transparent"
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.label
                PathIcon {
                    visible: option.on
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    size: 14; lineWidth: 2.4
                    path: "M5 12l5 5L20 7"
                    color: option.ListView.isCurrentItem || mouse.containsMouse ? picker.selInk : picker.t.text
                }
                Column {
                    x: 30; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 38
                    Text {
                        id: label
                        width: parent.width
                        elide: Text.ElideRight
                        text: option.modelData.label
                        color: option.ListView.isCurrentItem || mouse.containsMouse ? picker.selInk : picker.t.text
                        font.family: picker.previewFonts ? option.modelData.value : picker.t.font
                        font.pixelSize: Theme.fs(picker.previewFonts ? 15 : 13)
                    }
                    Text {
                        id: sub
                        visible: !!option.modelData.sub
                        width: parent.width
                        elide: Text.ElideRight
                        text: option.modelData.sub || ""
                        color: option.ListView.isCurrentItem || mouse.containsMouse ? picker.selInk : picker.t.muted
                        font.family: picker.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: picker.choose(option.modelData.value) }
            }
        }
        ScrollBar { flickable: listView; anchors.right: parent.right; anchors.rightMargin: 3; y: listView.y; height: listView.height }
    }
}
