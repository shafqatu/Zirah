import QtQuick
import QtQuick.Layouts
import Zirah.Ui
import Zirah.App

// How a report travels (the board "How a report travels"): three places, and
// nothing in between.
PageBody {
    id: page
    readonly property var stations: [
        { h: Look.blue, i: Look.more.computer, t: qsTr("This computer"), tag: qsTr("Yours"),
          rows: [qsTr("Notices: the desktop’s keeper, or you"), qsTr("Writes where it failed, and the app’s last lines"), qsTr("Cleans out names, paths and addresses"),
                 qsTr("Shows you all of it"), qsTr("Sends, or waits until you’re online")] },
        { h: Look.teal, i: Look.more.server, t: Problems.host, tag: qsTr("Zirah’s own"),
          rows: [qsTr("At most 64 KB a report"), qsTr("No address kept: a one-hour code against floods"), qsTr("Groups the same crash"),
                 qsTr("Deletes after 90 days, or sooner with your key")] },
        { h: "#7C3AED", i: Look.more.people, t: qsTr("Zirah’s makers"), tag: qsTr("Private"),
          rows: [qsTr("Read and group"), qsTr("Fix it in the code"), qsTr("Mark it: Fixed in %1").arg("0.9.7")] }]
    link: qsTr("What we keep, and why")
    onLinkClicked: Problems.showPage("privacy")
    buttons: [ PushButton { text: qsTr("Done"); primary: true; onClicked: Problems.back() } ]

    Hero {
        Layout.fillWidth: true
        hue: Look.teal
        icon: Look.more.server
        title: qsTr("How a report travels")
        sub: qsTr("Three places, and nothing in between.")
        move: "draws"
        moveText: qsTr("The professor draws the way.")
    }

    // The three places, with what goes between them
    RowLayout {
        Layout.fillWidth: true
        spacing: 0
        Station { station: page.stations[0] }
        Arrow { words: qsTr("HTTPS, only to %1").arg(Problems.host) }
        Station { station: page.stations[1] }
        Arrow { words: qsTr("Only the keeper opens the reading page, with a one-time code to a mailbox with its own second step") }
        Station { station: page.stations[2] }
    }
    Text {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: "↩ " + qsTr("Once a day, by number only: “Fixed in %1” shows in Control Panel › Privacy").arg("0.9.7")
        color: Look.mono ? Look.ink : Look.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
    }

    component Station: PlainCard {
        id: st
        property var station: ({})
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 1
        implicitHeight: stCol.implicitHeight + 30
        Rectangle { width: parent.width; height: 4; radius: Look.square ? 0 : 2; color: Look.mono ? Look.ink : st.station.h }
        Column {
            id: stCol
            x: 14; y: 16; width: parent.width - 28
            spacing: 10
            Row {
                spacing: 10
                IconBox { size: 36; hue: st.station.h; path: st.station.i }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: st.station.t; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold }
                    Text { text: st.station.tag; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
            Repeater {
                model: st.station.rows
                delegate: Row {
                    required property string modelData
                    required property int index
                    spacing: 8
                    width: stCol.width
                    Rectangle {
                        width: 20; height: 20; radius: Look.square ? 0 : 10
                        color: Look.mono ? Look.ink : Look.hue(st.station.h).mid
                        Text { anchors.centerIn: parent; text: index + 1; color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                    }
                    Text { width: parent.width - 28; wrapMode: Text.Wrap; text: modelData; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                }
            }
        }
    }

    component Arrow: Item {
        id: arrow
        property string words: ""
        Layout.preferredWidth: 96
        Layout.fillHeight: true
        // Tall enough for its words, so the row makes room for them in every language
        implicitHeight: label.y + label.implicitHeight + 14
        Accessible.role: Accessible.StaticText
        Accessible.name: words
        PathIcon {
            id: shaft
            anchors.horizontalCenter: parent.horizontalCenter
            y: 34
            size: 30; lineWidth: 2
            path: "M3 12h17 M14 6l6 6-6 6"
            color: Look.mono ? Look.ink : Look.accent
            transform: Scale { origin.x: 15; xScale: arrow.LayoutMirroring.enabled ? -1 : 1 }
        }
        Text {
            id: label
            anchors.top: shaft.bottom; anchors.topMargin: 6
            x: 6; width: parent.width - 12
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: arrow.words
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Repeater {
            model: [{ i: Look.more.hand, h: Look.green, t: qsTr("Nothing goes without your yes"), s: qsTr("Each time, or once for all") },
                    { i: Look.icons.globe, h: Look.blue, t: qsTr("One place only"), s: qsTr("Never to GitHub. Cloudflare stores them for us, in the EU") },
                    { i: Look.more.trash, h: Look.brown, t: qsTr("Gone after 90 days"), s: qsTr("or sooner, if you ask") }]
            delegate: PlainCard {
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: Math.max(66, fact.implicitHeight + 24)
                IconBox { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 34; hue: modelData.h; path: modelData.i }
                TwoLines { id: fact; x: 58; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 70; title: modelData.t; text: modelData.s }
            }
        }
    }
    Item { Layout.fillHeight: true }
}
