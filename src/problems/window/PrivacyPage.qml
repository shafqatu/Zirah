import QtQuick
import QtQuick.Layouts
import Zirah.Ui
import Zirah.App

// Problem reports: what we keep, and why (the board "Privacy page"): the
// fourteen answers are ../shared/ReportsPrivacy.qml.
PageBody {
    id: page
    link: qsTr("How a report travels")
    onLinkClicked: Problems.showPage("how")
    buttons: [ PushButton { text: qsTr("Done"); primary: true; onClicked: Problems.back() } ]

    Hero {
        Layout.fillWidth: true
        hue: Look.amber
        icon: Look.icons.shield
        title: qsTr("Problem reports: what we keep, and why")
        sub: qsTr("For reports you send, and the ones sent by themselves.")
        move: "books"
        moveText: qsTr("The professor looks it up.")
    }

    ReportsPrivacy {
        Layout.fillWidth: true
        columns: page.width > 900 ? 2 : 1
        blanks: Problems.blanks
    }
}
