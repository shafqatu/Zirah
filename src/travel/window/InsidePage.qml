import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// One file from what waits on another computer or in a cloud drive, into
// Downloads. (A drive in a drawer can't do this: that's its point.)
StepPage {
    id: page
    property var win: null
    property var files: []
    property string password: ""
    property string made: ""
    property string wanted: ""
    readonly property bool working: Travel.live.working === true
    readonly property var error: !working && Travel.live.error ? Travel.live.error : null
    leastHeight: 420
    note: Travel.problem || (error ? error.words : made ? qsTr("“%1” is in your Downloads. It’s on this computer now: delete it when you’ve used it.").arg(made.split("/").pop()) : qsTr("The trip password is used once and isn’t kept."))
    noteBad: Travel.problem !== "" || error !== null
    buttons: PushButton { height: 32; text: qsTr("Back"); property string command: "back"; onClicked: page.win.run(command) }
    Connections {
        target: Travel
        function onInside(files) { page.files = files }
        function onFetched(made) { page.made = made; page.wanted = "" }
    }
    StepHead { title: qsTr("Fetch a file from home"); text: qsTr("What waits on “%1” stays sealed there. Only the file you pick comes here.").arg(Travel.trip.place || "") }
    RowLayout {
        Layout.fillWidth: true
        visible: page.files.length === 0
        spacing: 12
        Field { id: field; Layout.fillWidth: true; Layout.preferredHeight: 38; input.echoMode: TextInput.Password; input.inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText; name: qsTr("Trip password"); placeholder: qsTr("Trip password"); onAccepted: open.clicked() }
        PushButton { id: open; height: 32; primary: true; enabled: field.text !== "" && !page.working; text: page.working ? qsTr("Looking…") : qsTr("See what’s there"); onClicked: { page.password = field.text; field.text = ""; Travel.listInside(page.password) } }
    }
    Field { id: search; visible: page.files.length > 0; Layout.fillWidth: true; Layout.preferredHeight: 34; placeholder: qsTr("Search by name"); name: qsTr("Search by name") }
    PlainCard {
        Layout.fillWidth: true; Layout.fillHeight: true
        Door { anchors.centerIn: parent; size: 112; visible: page.files.length === 0 }      // (still closed)
        ListView {
            id: view
            anchors.fill: parent; anchors.margins: 6
            clip: true; boundsBehavior: Flickable.StopAtBounds
            model: { const w = search.text.trim().toLowerCase(); return w ? page.files.filter((f) => f.path.toLowerCase().indexOf(w) >= 0) : page.files }
            delegate: Item {
                id: row
                required property var modelData
                width: view.width; height: 46
                Rectangle { anchors.fill: parent; radius: VirusLook.square ? 0 : 6; color: over.hovered ? Theme.c.hover : "transparent" }
                HoverHandler { id: over }
                TwoLines { anchors { left: parent.left; leftMargin: 12; right: get.left; rightMargin: 12; verticalCenter: parent.verticalCenter } title: row.modelData.path.split("/").pop(); text: row.modelData.path.split("/").slice(0, -1).join(" › ") + " · " + Travel.sizeText(row.modelData.size); titleSize: 13; textSize: 11.5; one: true; middle: true }
                PushButton { id: get; anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } height: 28; enabled: !page.working; text: page.working && page.wanted === row.modelData.path ? qsTr("Fetching…") : qsTr("Fetch"); onClicked: { page.made = ""; page.wanted = row.modelData.path; Travel.fetch(row.modelData.path, page.password) } }
            }
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (e) => view.contentY = Math.max(0, Math.min(Math.max(0, view.contentHeight - view.height), view.contentY - (e.pixelDelta.y || e.angleDelta.y / 2)))
            }
            ScrollBar { flickable: view; anchors.right: parent.right; height: view.height }
        }
    }
}
