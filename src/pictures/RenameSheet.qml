import QtQuick
import Ferrix.Ui
import Ferrix.Pictures

// Rename (F2): a small card with the name picked, the kind kept
Item {
    id: sheet
    property string error: ""
    signal closed()
    visible: false
    function open() {
        const n = PicturesApp.name
        const dot = n.lastIndexOf(".")
        field.text = dot > 0 ? n.substring(0, dot) : n
        error = ""
        visible = true
        field.input.forceActiveFocus()
        field.input.selectAll()
    }
    function accept() {
        const e = PicturesApp.rename(field.text)
        if (e === "") { visible = false; closed() } else error = e
    }
    Rectangle { anchors.fill: parent; color: Tokens.mono ? Qt.rgba(1, 1, 1, 0.6) : Qt.rgba(0, 0, 0, 0.3); MouseArea { anchors.fill: parent; onClicked: { sheet.visible = false; sheet.closed() } } }
    Rectangle {
        anchors.centerIn: parent
        width: 400; height: col.height + 36
        radius: Tokens.r
        color: Theme.t.popSolid
        border.width: 1; border.color: Tokens.popBorder
        MouseArea { anchors.fill: parent }
        Column {
            id: col
            x: 18; y: 18; width: parent.width - 36; spacing: 12
            Text { text: qsTr("Rename"); font.family: Tokens.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold; color: Theme.t.text }
            Row {
                width: parent.width; spacing: 6
                Field { id: field; width: parent.width - suffix.implicitWidth - 6; name: qsTr("Name"); onAccepted: sheet.accept() }
                Text { id: suffix; anchors.verticalCenter: parent.verticalCenter; text: PicturesApp.suffix !== "" ? "." + PicturesApp.suffix : ""; font.family: Tokens.font; font.pixelSize: Theme.fs(13); color: Theme.t.muted }
            }
            Text { visible: sheet.error !== ""; width: parent.width; wrapMode: Text.WordWrap; text: sheet.error; font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.badInk }
            Row {
                anchors.right: parent.right; spacing: 8
                PushButton { text: qsTr("Cancel"); onClicked: { sheet.visible = false; sheet.closed() } }
                PushButton { text: qsTr("Rename"); primary: true; onClicked: sheet.accept() }
            }
        }
    }
    Keys.onEscapePressed: { visible = false; closed() }
}
