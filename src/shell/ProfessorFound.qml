import QtQuick
import Zirah.Ui
import Zirah.Shell

// In the professor's card: what search found when he asked it for one of the
// person's files (search by meaning; canvas board SearchMeaningAround, "The
// professor"). He gets the names and nothing more. He reads one only when the
// person presses "Let him read it" beside it: then its words go to the AI on
// this computer, for that one answer, and are kept nowhere.
Column {
    id: found
    required property var of           // {state, files: [{path, name, where, kind, filter, thumb, page, picture}], readName}
    property bool canRead: true
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property real radius: Math.min(10, Math.max(0, t.popRadius) * 1.4)
    signal open(string path, int page)
    signal read(var file)
    spacing: 8

    Text {
        width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
        text: found.of.state === "looking" ? qsTr("Asking search…") : (found.of.files || []).length === 1 ? qsTr("I asked search. This looks right:") : qsTr("I asked search. These look right, the first one most:")
        color: found.of.state === "looking" ? found.t.muted : found.t.text
        font.family: found.t.font; font.pixelSize: Theme.fs(14)
    }
    Rectangle {
        visible: (found.of.files || []).length > 0
        width: parent.width; height: rows.height + 2
        radius: found.radius
        color: "transparent"
        border.width: 1; border.color: found.mono ? found.t.text : found.t.divider
        Column {
            id: rows
            x: 1; y: 1; width: parent.width - 2
            Repeater {
                model: found.of.files || []
                delegate: Item {
                    id: file
                    required property var modelData
                    required property int index
                    readonly property bool readable: found.canRead && !modelData.picture
                    width: rows.width; height: 56 + (index === 0 && readable ? 38 : 0)
                    Rectangle { visible: file.index > 0; width: parent.width; height: 1; color: found.mono ? found.t.text : found.t.divider }
                    SearchBadge { id: badge; x: 12; y: 12; size: 32; name: file.modelData.name || ""; filter: file.modelData.filter || ""; thumb: file.modelData.thumb || "" }
                    Column {
                        x: 54; y: 10; width: parent.width - x - openButton.width - 22
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideMiddle; text: file.modelData.name; color: found.t.text; font.family: found.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideMiddle; text: file.modelData.where || ""; color: found.t.muted; font.family: found.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    PushButton {
                        id: openButton
                        anchors.right: parent.right; anchors.rightMargin: 11; y: 13
                        height: 30; fontSize: 12.5; padding: 12
                        text: qsTr("Open")
                        onClicked: found.open(file.modelData.path, file.modelData.page || 0)
                    }
                    // On the best one a button of its own, on the others a quieter one
                    PushButton {
                        visible: file.index === 0 && file.readable
                        x: 54; y: 52; height: 30; fontSize: 12.5; padding: 12
                        primary: found.of.readName === undefined
                        text: qsTr("Let him read it")
                        onClicked: found.read(file.modelData)
                    }
                    MouseArea {
                        visible: file.index > 0 && file.readable
                        anchors.right: openButton.left; anchors.rightMargin: 8; y: 13; width: 30; height: 30
                        hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        Accessible.role: Accessible.Button; Accessible.name: qsTr("Let him read “%1”").arg(file.modelData.name)
                        onClicked: found.read(file.modelData)
                        ToolTip2 { text: qsTr("Let him read it"); shown: parent.containsMouse }
                        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; color: parent.containsMouse ? found.t.accent : found.t.muted; path: "M4 5h6a2 2 0 0 1 2 2v12a2 2 0 0 0-2-2H4z M20 5h-6a2 2 0 0 0-2 2v12a2 2 0 0 1 2-2h6z" }
                    }
                }
            }
        }
    }
    Row {
        visible: (found.of.files || []).length > 0
        spacing: 7
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; color: found.t.muted; path: "M6 11h12v9H6z M8.5 11V8a3.500 3.500 0 0 1 7 0v3" }
        Text {
            width: Math.min(implicitWidth, found.width - 21); wrapMode: Text.Wrap
            text: { const n = (found.of.files || []).length
                    return n === 1 ? qsTr("He got one name from search, not what’s in the file.") : n === 2 ? qsTr("He got two names from search, not what’s in them.") : qsTr("He got three names from search, not what’s in them.") }
            color: found.t.muted; font.family: found.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Row {
        visible: (found.of.readName || "") !== ""
        spacing: 7
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.6; color: found.mono ? found.t.text : AiLook.okInk; path: "M5 12.5l4.5 4.5L19 7.5" }
        Text {
            width: Math.min(implicitWidth, found.width - 21); elide: Text.ElideMiddle
            text: qsTr("You let him read %1").arg(found.of.readName || "")
            color: found.t.text; font.family: found.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
    }
    // A name for the button, when the pointer rests on it
    component ToolTip2: Rectangle {
        property string text
        property bool shown: false
        visible: shown
        anchors.bottom: parent.top; anchors.horizontalCenter: parent.horizontalCenter; anchors.bottomMargin: 2
        width: tip.implicitWidth + 14; height: tip.implicitHeight + 8; z: 9
        radius: found.t.popRadius === 0 ? 0 : 6
        color: found.t.popSolid; border.width: 1; border.color: found.mono ? found.t.text : found.t.divider
        Text { id: tip; anchors.centerIn: parent; text: parent.text; color: found.t.text; font.family: found.t.font; font.pixelSize: Theme.fs(11.5) }
    }
}
