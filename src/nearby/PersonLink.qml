import QtQuick
import Zirah.Ui
import Zirah.Pim

// Names for devices, from Contacts (the design's board "Nearby Share"): a
// device you keep can carry a contact's name and picture. The link is kept
// on this computer by the device's key (Calendar and Contacts' service),
// never written to the contact on the server, and Nearby gets only the name
// and picture for that key. "Is 'Jordan's MacBook' Jordan Kim's?" picks the
// person; "Not them" takes the link off.
Item {
    id: link
    property string key: ""            // the device's key (its certificate's fingerprint)
    property string device: ""         // its own name ("Jordan’s MacBook")
    property var person: ({ known: false })
    property bool picking: false
    property var found: []
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    implicitHeight: picking ? pickCol.implicitHeight : 22
    function refresh() {
        if (!key) return
        Pim.ask("deviceName", { key: link.key }, function (r) { link.person = r || ({ known: false }) })
    }
    function search(text) { Pim.ask("peopleNamed", { text: text }, function (r) { link.found = (r && r.people) || [] }) }
    onKeyChanged: refresh()
    Component.onCompleted: refresh()
    Connections { target: Pim; function onChanged(what) { if (what === "contacts" || what === "connected") link.refresh() } }

    // Linked: the person, and "Not them"
    Row {
        visible: !link.picking
        spacing: 7
        height: 22
        Rectangle {
            width: 20; height: 20; radius: 10; anchors.verticalCenter: parent.verticalCenter
            visible: !!link.person.known
            color: link.mono ? "#FFFFFF" : (link.person.tint || "#64748B")
            border.width: link.mono ? 1 : 0; border.color: "#000000"
            clip: true
            Text { anchors.centerIn: parent; visible: !photo.visible; text: link.person.initials || ""; color: link.mono ? "#000000" : "#FFFFFF"; font.family: link.t.font; font.pixelSize: Theme.fs(8.5); font.weight: Font.Bold }
            Image { id: photo; anchors.fill: parent; visible: !!link.person.photo && status === Image.Ready; source: link.person.photo ? "image://pim/" + link.person.uid : ""; sourceSize: Qt.size(40, 40); fillMode: Image.PreserveAspectCrop }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: link.person.known ? qsTr("%1’s").arg(link.person.name) : qsTr("Whose is it?")
            color: link.person.known ? link.c.text : link.c.accent
            font.family: link.t.font; font.pixelSize: Theme.fs(11.5); font.weight: link.person.known ? Font.DemiBold : Font.Normal
            MouseArea { anchors.fill: parent; anchors.margins: -3; cursorShape: Qt.PointingHandCursor; onClicked: { link.picking = true; link.search("") } }
        }
        Text {
            visible: !!link.person.known
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Not them")
            color: link.c.muted; font.family: link.t.font; font.pixelSize: Theme.fs(11)
            MouseArea { anchors.fill: parent; anchors.margins: -3; cursorShape: Qt.PointingHandCursor
                        onClicked: Pim.ask("linkDevice", { key: link.key, uid: "", device: link.device }, function () { link.refresh() }) }
        }
    }

    // Picking: type a name, choose from Contacts
    Column {
        id: pickCol
        visible: link.picking
        width: parent.width
        spacing: 4
        Row {
            spacing: 6
            Field { id: who; width: Math.min(220, link.width - 70); placeholder: qsTr("Someone in Contacts"); onTextChanged: link.search(text) }
            FButton { text: qsTr("Cancel"); padding: 8; onClicked: link.picking = false }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Is “%1” theirs? Kept on this computer by the device’s key; nothing is added to the contact on the server.").arg(link.device)
            color: link.c.muted; font.family: link.t.font; font.pixelSize: Theme.fs(10.5)
        }
        Repeater {
            model: link.found.slice(0, 5)
            delegate: Rectangle {
                required property var modelData
                width: pickCol.width; height: 24; radius: link.c.square ? 0 : 5
                color: pickArea.containsMouse ? link.c.hover : "transparent"
                Text { x: 6; anchors.verticalCenter: parent.verticalCenter; text: parent.modelData.name + (parent.modelData.org ? " · " + parent.modelData.org : ""); color: link.c.text; font.family: link.t.font; font.pixelSize: Theme.fs(11.5) }
                MouseArea {
                    id: pickArea
                    anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: Pim.ask("linkDevice", { key: link.key, uid: parent.modelData.uid, device: link.device }, function () { link.picking = false; link.refresh() })
                }
            }
        }
    }
}
