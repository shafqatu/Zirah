import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import Zirah.Ui
import Zirah.App

// A problem, in your own words (the board "A problem"): what kind, what
// happened and what you expected. The whole report shows before it goes.
PageBody {
    id: page
    readonly property string name: Problems.app.name || ""
    readonly property var kinds: [
        { value: "doesnt-work", label: qsTr("Doesn’t work"), icon: Look.more.notworking },
        { value: "looks-wrong", label: qsTr("Looks wrong"), icon: Look.more.wrong },
        { value: "too-slow", label: qsTr("Too slow"), icon: Look.more.slow },
        { value: "closed-or-froze", label: qsTr("Closed or froze"), icon: Look.more.broken },
        { value: "idea", label: qsTr("An idea"), icon: Look.more.bulb }]
    note: qsTr("Never with it: your files, their names, other apps.")
    buttons: [
        PushButton { text: qsTr("Cancel"); onClicked: Problems.close() },
        PushButton { text: qsTr("Look at the report"); primary: true; enabled: Problems.happened.trim() !== ""; onClicked: Problems.look() }
    ]

    Hero {
        Layout.fillWidth: true
        appId: Problems.app.id || ""
        title: qsTr("Report a problem with %1").arg(page.name)
        sub: qsTr("Tell what went wrong. You’ll see the whole report before it goes.")
        move: "thinking"
        moveText: qsTr("The professor thinks it over.")
        extra: Dropdown {
            y: 4
            width: 280
            menu: Window.window ? Window.window.menu : null
            options: Problems.apps
            current: Problems.app.id
            onPicked: (v) => Problems.pickApp(v)
            Accessible.name: qsTr("Which app")
        }
    }

    Text { text: qsTr("What kind of problem?"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Repeater {
            model: page.kinds
            delegate: Rectangle {
                id: tile
                required property var modelData
                readonly property bool on: Problems.problemKind === modelData.value
                Layout.fillWidth: true
                implicitHeight: 84
                radius: Look.cardR
                color: on ? Look.accentSoft : Look.card
                border.width: on ? 2 : 1
                border.color: on ? Look.accent : Look.cardBorder
                Column {
                    anchors.centerIn: parent
                    width: parent.width - 16
                    spacing: 8
                    PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 28; lineWidth: 1.6; path: tile.modelData.icon; color: tile.on ? Look.accent : Theme.c.text }
                    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: tile.modelData.label; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: tile.on ? Font.DemiBold : Font.Normal }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Problems.problemKind = tile.modelData.value }
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checked: on
                Accessible.onPressAction: Problems.problemKind = modelData.value
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 300
        spacing: 12
        PlainCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Column {
                x: 14; y: 12; width: parent.width - 28
                spacing: 8
                Text { text: qsTr("What happened?"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                WordsBox {
                    width: parent.width; height: 150
                    name: qsTr("What happened?")
                    placeholder: qsTr("What you did, and what went wrong.")
                    text: Problems.happened
                    onEdited: (t) => Problems.happened = t
                }
                Text { text: qsTr("What did you expect?"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; topPadding: 6 }
                WordsBox {
                    width: parent.width; height: 70
                    name: qsTr("What did you expect?")
                    text: Problems.expected
                    onEdited: (t) => Problems.expected = t
                }
            }
        }
        PlainCard {
            Layout.preferredWidth: 430
            Layout.maximumWidth: 430
            Layout.fillHeight: true
            Column {
                x: 14; y: 12; width: parent.width - 28
                spacing: 2
                Text { text: qsTr("What goes with it"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; bottomPadding: 4 }
                PartRow {
                    icon: Look.more.log; hue: "#7C3AED"
                    title: qsTr("What %1 wrote in the last 10 minutes").arg(page.name)
                    text: Problems.logCount > 0 ? qsTr("Cleaned, like every report") : qsTr("It wrote nothing.")
                    checked: Problems.parts.log && Problems.logCount > 0
                    onToggled: (on) => Problems.setPart("log", on)
                }
                PartRow {
                    icon: Look.more.computer; hue: Look.teal
                    title: qsTr("This computer"); text: Problems.factsLine
                    checked: Problems.parts.facts
                    onToggled: (on) => Problems.setPart("facts", on)
                }
                Item { width: 1; height: 8 }
                Paper {
                    visible: Problems.logCount > 0 && Problems.parts.log
                    width: parent.width; height: 120
                    text: Problems.logPreview
                }
            }
        }
    }
}
