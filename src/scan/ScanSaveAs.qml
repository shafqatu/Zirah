import QtQuick
import Zirah.Ui
import Zirah.Scan
import "Icons.js" as Icons

// "Save as", at the foot of the right panel: one PDF (with its text made
// searchable) or pictures (PNG or JPEG, one file a page, in a folder of their
// own); the name, the folder, and Save, which turns into a green "Saved".
Column {
    id: box
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var scan: win.scan
    readonly property bool pictures: ScanApp.saveAs === "pictures"
    readonly property bool done: scan.stage === "saved" && scan.saved !== null && scan.saved.kind !== "reader"
    spacing: 9

    Text {
        text: qsTr("Save as")
        color: box.c.muted; font.family: box.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Row {
        spacing: 6
        Repeater {
            model: [{ id: "pdf", label: qsTr("PDF"), sub: qsTr("one file"), d: Icons.doc },
                    { id: "pictures", label: qsTr("Pictures"), sub: qsTr("PNG or JPEG"), d: Icons.picture }]
            ScanTile {
                required property var modelData
                width: (box.width - 6) / 2
                label: modelData.label
                sub: modelData.sub
                on: ScanApp.saveAs === modelData.id
                enabled: !box.scan.saving
                onClicked: ScanApp.saveAs = modelData.id
                PathIcon { size: 20; lineWidth: Icons.stroke(size); path: modelData.d; color: parent.on && !box.c.mono ? box.c.accent : box.c.text }
            }
        }
    }
    // PDF: the words in it can be found and copied
    Item {
        visible: !box.pictures
        width: parent.width
        height: Math.max(22, searchText.implicitHeight)
        opacity: ScanSession.canRead ? 1 : 0.5
        Rectangle {
            id: tick
            anchors.verticalCenter: parent.verticalCenter
            width: 16; height: 16; radius: box.c.mono ? 0 : 4
            readonly property bool on: ScanSession.searchable && ScanSession.canRead
            color: on ? (box.c.mono ? "#000000" : box.c.accent) : box.c.card
            border.width: on ? 0 : 1.5; border.color: box.c.muted
            PathIcon { visible: tick.on; anchors.centerIn: parent; size: 11; lineWidth: Icons.stroke(size); path: Icons.check; color: "#FFFFFF" }
        }
        Text {
            id: searchText
            anchors.left: tick.right; anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.Wrap
            textFormat: Text.StyledText
            text: ScanSession.canRead ? qsTr("Searchable text") + " <font color=\"" + box.c.muted + "\">· " + qsTr("English, read on this computer") + "</font>"
                                      : qsTr("Searchable text") + " <font color=\"" + box.c.muted + "\">· " + qsTr("Tesseract’s English isn’t installed") + "</font>"
            color: box.c.text; font.family: box.t.font; font.pixelSize: Theme.fs(12)
        }
        MouseArea {
            anchors.fill: parent
            enabled: ScanSession.canRead
            cursorShape: Qt.PointingHandCursor
            onClicked: ScanSession.searchable = !ScanSession.searchable
            Accessible.role: Accessible.CheckBox
            Accessible.name: qsTr("Searchable text")
            Accessible.checked: tick.on
        }
    }
    // Pictures: PNG or JPEG, one a page
    Row {
        visible: box.pictures
        spacing: 10
        Segmented {
            options: [{ value: "png", label: "PNG" }, { value: "jpeg", label: "JPEG" }]
            current: ScanApp.pictureType
            onPicked: (v) => ScanApp.pictureType = v
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("one file per page")
            color: box.c.muted; font.family: box.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Field {
        width: parent.width
        text: box.scan.name
        name: qsTr("Name")
        placeholder: qsTr("Name")
        onEdited: box.scan.name = text
        onAccepted: box.win.save()
    }
    Dropdown {
        id: folderPick
        width: parent.width
        text: qsTr("In %1").arg(ScanApp.folderLabel(ScanApp.folder))
        onClicked: box.win.pickFolder(folderPick)
        Accessible.name: qsTr("Folder: %1").arg(ScanApp.displayPath(ScanApp.folder))
    }
    // Save; once saved, a green "Saved" until the pages change
    Rectangle {
        visible: box.done
        width: parent.width
        height: 38
        radius: box.c.mono ? 0 : Math.min(box.t.pRadius, 9)
        color: box.c.mono ? "#FFFFFF" : box.c.ok
        border.width: box.c.mono ? 2 : 0
        border.color: "#000000"
        Row {
            anchors.centerIn: parent
            spacing: 7
            PathIcon { size: 15; lineWidth: Icons.stroke(size); path: Icons.check; color: box.c.mono ? "#000000" : "#FFFFFF"; anchors.verticalCenter: parent.verticalCenter }
            Text { text: qsTr("Saved"); color: box.c.mono ? "#000000" : "#FFFFFF"; font.family: box.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
        }
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Saved")
    }
    PushButton {
        id: saveButton
        visible: !box.done
        width: parent.width
        primary: true
        fontSize: 14
        icon: Icons.save
        text: box.scan.saving ? qsTr("Saving…") : qsTr("Save")
        enabled: ScanSession.count > 0 && ScanSession.busy === "" && !box.scan.saving && Scanner.state !== "scanning"
        property string command: "save"
        onClicked: box.win.run(command)
        // (its key: Ctrl+S)
        HoverHandler { id: saveHover }
        HoverTip { target: saveButton; hovered: saveHover.hovered; command: saveButton.command; text: saveButton.text }
    }
}
