import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// Share… (0.9.7, board "From someone else"): a workflow goes as a file, by
// Nearby Share, or as text to paste. Before it goes, what changes on the way:
// your folders become questions for whoever gets it, your web hook and the
// web addresses you allowed stay here, and it arrives view only.
Rectangle {
    id: sheet
    required property var app
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var editor: Workflows.editor
    property var preview: ({})
    width: 600; height: col.height + 40
    radius: Tokens.sheetRadius
    color: Tokens.sheet
    border.width: Tokens.mono ? 2 : 1; border.color: Tokens.mono ? Tokens.ink : Theme.t.popBorder
    onVisibleChanged: if (visible) preview = editor.sharePreview()
    MouseArea { anchors.fill: parent }

    function done(why) {
        if (why !== "") { app.toast(why); return }
        app.sheet = ""
    }
    Connections {
        target: Workflows
        function onChosen(purpose, paths) { if (purpose === "share-folder") sheet.done(sheet.editor.shareTo("file", paths[0])) }
    }

    Column {
        id: col
        x: 22; y: 20; width: parent.width - 44
        spacing: 14
        Row {
            spacing: 12
            Rectangle {
                width: 40; height: 40; radius: Tokens.square ? 0 : 8
                color: Tokens.squareBg(sheet.editor.hue)
                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                PathIcon { anchors.centerIn: parent; path: Icons.share; size: 20; color: Tokens.squareInk(sheet.editor.hue); lineWidth: 2 }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text { text: qsTr("Share “%1”").arg(sheet.editor.name); color: sheet.c.text; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold; font.family: sheet.t.font }
                Text { text: qsTr("It arrives view only: nothing in it runs until they allow it."); color: sheet.c.muted; font.pixelSize: Theme.fs(12); font.family: sheet.t.font }
            }
        }
        Rectangle {
            width: parent.width; height: goes.height + 24
            radius: Tokens.square ? 0 : 10
            color: sheet.c.card
            border.width: 1; border.color: sheet.c.cardBorder
            Row {
                x: 14; y: 12
                spacing: 16
                Column {
                    width: 96
                    spacing: 4
                    FxIcon { anchors.horizontalCenter: parent.horizontalCenter; iconId: "workflows"; size: 44 }
                    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; text: sheet.preview.file || ""; color: sheet.c.text; font.pixelSize: Theme.fs(11); font.family: sheet.t.monoFont }
                    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: Workflows.sizeText(sheet.preview.size || 0); color: sheet.c.muted; font.pixelSize: Theme.fs(11); font.family: sheet.t.font }
                }
                Column {
                    id: goes
                    width: col.width - 28 - 96 - 16
                    spacing: 7
                    Text { text: qsTr("WHAT CHANGES ON THE WAY"); color: sheet.c.muted; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: sheet.t.font }
                    Repeater {
                        model: [
                            { d: Icons.folder, text: (sheet.preview.questions || []).length
                                ? qsTr("Your folders, boxes and network go as questions for whoever gets it:") : qsTr("No folders of yours are in it."),
                              subs: (sheet.preview.questions || []).map((q) => q.text + (q.was ? "  (" + q.was + ")" : "")) },
                            { d: Icons.hook, text: sheet.preview.hook ? qsTr("Your web hook’s address and secret stay on this computer.") : qsTr("The web addresses you allowed stay on this computer; they allow their own.") },
                            { d: Icons.eye, text: qsTr("It arrives view only, showing what it can reach.") }
                        ].concat(sheet.preview.commands ? [{ d: Icons.terminal, text: qsTr("It has a Run a command box: they’ll be offered to take it out.") }] : [])
                        delegate: Row {
                            required property var modelData
                            width: goes.width
                            spacing: 8
                            PathIcon { path: modelData.d; size: 15; color: sheet.c.text; lineWidth: 2 }
                            Column {
                                width: parent.width - 23
                                spacing: 2
                                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: sheet.c.text; font.pixelSize: Theme.fs(12); font.family: sheet.t.font }
                                Repeater {
                                    model: modelData.subs || []
                                    delegate: Text { required property string modelData; width: goes.width - 23; elide: Text.ElideRight; text: "· " + modelData; color: sheet.c.muted; font.pixelSize: Theme.fs(11.5); font.family: sheet.t.font }
                                }
                            }
                        }
                    }
                }
            }
        }
        // Three ways
        Row {
            width: parent.width
            spacing: 10
            Repeater {
                model: [
                    { how: "file", d: Icons.file, title: qsTr("Save as a file…"), sub: qsTr("Choose a folder; send it any way you like") },
                    { how: "nearby", d: Icons.phone, title: qsTr("Nearby Share"), sub: qsTr("To a computer or phone near you") },
                    { how: "text", d: Icons.copy, title: qsTr("Copy as text"), sub: qsTr("Paste it in a message; they paste it in Workflows") }
                ]
                delegate: Rectangle {
                    required property var modelData
                    width: (col.width - 20) / 3; height: 86
                    radius: Tokens.square ? 0 : 10
                    color: hov.containsMouse ? Tokens.rgba(sheet.t.accent, Tokens.dark ? 0.2 : 0.07) : sheet.c.card
                    border.width: hov.containsMouse ? 2 : 1
                    border.color: hov.containsMouse ? (Tokens.mono ? Tokens.ink : sheet.t.accent) : sheet.c.cardBorder
                    Column {
                        x: 12; y: 11; width: parent.width - 24
                        spacing: 5
                        PathIcon { path: modelData.d; size: 18; color: sheet.c.text; lineWidth: 2 }
                        Text { width: parent.width; elide: Text.ElideRight; text: modelData.title; color: sheet.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: sheet.t.font }
                        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData.sub; color: sheet.c.muted; font.pixelSize: Theme.fs(11); font.family: sheet.t.font }
                    }
                    MouseArea {
                        id: hov
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (modelData.how === "file") Workflows.choose("share-folder", qsTr("Where should the file go?"), true, false, "")
                            else sheet.done(sheet.editor.shareTo(modelData.how))
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.title
                    }
                }
            }
        }
        Item { width: 1; height: 16 }
    }
    PushButton {
        anchors.right: parent.right; anchors.rightMargin: 22; anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        text: qsTr("Close"); onClicked: sheet.app.sheet = ""
    }
}
