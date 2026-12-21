import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// Edit tags: one song or many. "All" shows what they share (a field they
// don't is "Mixed" and stays as each has it unless typed over) and the
// cover; "Each song" their own titles and numbers; "Lyrics" the words;
// "Loudness" measures them and writes ReplayGain. Saved into the files.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 50
    property string tab: "all"
    property int lyricsSong: 0
    property string demoSummary: ""
    readonly property var f: editor.fields
    signal done()

    function open(paths, startTab) {
        editor.paths = paths
        editor.reset()
        tab = startTab || "all"
        lyricsSong = 0
        pictures.visible = false
        visible = true
    }
    function close() { visible = false; done() }

    TagEditor { id: editor }

    Rectangle { anchors.fill: parent; color: Theme.t.ovBg; MouseArea { anchors.fill: parent } }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 580)
        height: Math.min(parent.height - 40, body.implicitHeight + 32)
        Column {
            id: body
            x: 20; y: 18
            width: card.width - 40
            spacing: 12

            Row {
                spacing: 10
                Text {
                    text: editor.count === 1 ? qsTr("Edit song") : qsTr("Edit %1 songs").arg(editor.count)
                    color: Tokens.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold
                }
                Text {
                    y: 5
                    text: [sheet.f.album ? sheet.f.album.value : "", sheet.f.albumArtist ? sheet.f.albumArtist.value : ""].filter((s) => s !== "").join(" · ")
                    color: Tokens.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                }
            }
            Segmented {
                width: parent.width
                options: [{ label: editor.count === 1 ? qsTr("This song") : qsTr("All %1 songs").arg(editor.count), value: "all" },
                          { label: qsTr("Each song"), value: "each" }, { label: qsTr("Lyrics"), value: "lyrics" }, { label: qsTr("Loudness"), value: "loudness" }]
                current: sheet.tab
                onPicked: (v) => sheet.tab = v
            }

            // ---- All ----
            Item {
                visible: sheet.tab === "all"
                width: parent.width
                height: Math.max(coverCol.height, fields.height)
                Column {
                    id: coverCol
                    width: 150
                    spacing: 8
                    Item {
                        width: 150; height: 150
                        Cover { anchors.fill: parent; source: editor.art.url || ""; radius: Tokens.square ? 0 : 6 }
                        Rectangle {
                            visible: editor.art.present || editor.art.changed
                            anchors.bottom: parent.bottom; width: parent.width; height: 24
                            color: Qt.rgba(0, 0, 0, 0.55)
                            Text {
                                anchors.centerIn: parent
                                text: editor.art.mixed ? qsTr("Different in each") : editor.art.removed ? qsTr("Removed") : editor.count > 1 ? qsTr("In all %1 files").arg(editor.count) : qsTr("In the file")
                                color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                            }
                        }
                        DropArea {
                            anchors.fill: parent
                            onDropped: (drop) => { if (drop.hasUrls) editor.setArtFile(drop.urls[0].toString()) }
                        }
                    }
                    Row {
                        spacing: 6
                        PageButton { width: 72; text: qsTr("Change…"); onClicked: { pictureList.model = AudioApp.pictureFiles(editor.paths); pictures.visible = true } }
                        PageButton { width: 72; text: qsTr("Remove"); enabled: editor.art.present || editor.art.changed; onClicked: editor.removeArt() }
                    }
                    Text {
                        width: 150; wrapMode: Text.WordWrap
                        text: qsTr("Drop a picture here. cover.jpg beside the files is used when a file has none.")
                        color: Tokens.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Column {
                    id: fields
                    x: 166
                    width: parent.width - 166
                    spacing: 6
                    component TagField: Column {
                        id: tf
                        property string field: ""
                        property string label: ""
                        property bool wide: false
                        width: wide ? fields.width : (fields.width - 10) / 2
                        spacing: 3
                        Text { text: tf.label; color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        Field {
                            width: parent.width
                            text: sheet.f[tf.field] ? sheet.f[tf.field].value : ""
                            placeholder: sheet.f[tf.field] && sheet.f[tf.field].mixed ? qsTr("Mixed: keeps each song's") : ""
                            onEdited: editor.set(tf.field, text)
                        }
                    }
                    TagField { field: "album"; label: qsTr("Album"); wide: true }
                    Row { spacing: 10; TagField { field: "albumArtist"; label: qsTr("Album artist") } TagField { field: "year"; label: qsTr("Year") } }
                    Row { spacing: 10; TagField { field: "genre"; label: qsTr("Genre") } TagField { field: "composer"; label: qsTr("Composer") } }
                    TagField { field: "artist"; label: qsTr("Artist"); wide: true }
                    TagField { field: "title"; label: qsTr("Title"); wide: true }
                    Row {
                        spacing: 10
                        TagField { field: "disc"; label: qsTr("Disc") }
                        Column {
                            width: (fields.width - 10) / 2
                            spacing: 3
                            Text { text: qsTr("Tracks"); color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            Field {
                                visible: editor.count === 1
                                width: parent.width
                                text: sheet.f.track ? sheet.f.track.value : ""
                                onEdited: editor.set("track", text)
                            }
                            PageButton {
                                visible: editor.count > 1
                                width: parent.width
                                text: qsTr("Number in order")
                                onClicked: editor.numberTracks()
                            }
                        }
                    }
                }
            }

            // ---- Each song ----
            ListView {
                visible: sheet.tab === "each"
                width: parent.width
                height: Math.min(300, contentHeight)
                clip: true
                model: editor.songs
                spacing: 4
                delegate: Row {
                    required property int index
                    required property var modelData
                    width: ListView.view.width
                    spacing: 8
                    Field {
                        width: 46
                        text: modelData.track > 0 ? modelData.track : ""
                        onEdited: editor.setForSong(index, "track", text)
                    }
                    Field {
                        width: parent.width - 54
                        text: modelData.title || ""
                        onEdited: editor.setForSong(index, "title", text)
                    }
                }
            }

            // ---- Lyrics ----
            Item {
                visible: sheet.tab === "lyrics"
                width: parent.width
                height: 260
                ListView {
                    id: lyricSongs
                    width: 170; height: parent.height
                    clip: true
                    model: editor.songs
                    delegate: Rectangle {
                        required property int index
                        required property var modelData
                        width: 170; height: 28
                        radius: Tokens.square ? 0 : 6
                        color: index === sheet.lyricsSong ? Tokens.rowOn : "transparent"
                        Text {
                            x: 8; width: parent.width - 16; elide: Text.ElideRight
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.title || ""
                            color: index === sheet.lyricsSong ? Tokens.rowOnInk : Tokens.ink
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        Accessible.role: Accessible.ListItem; Accessible.name: modelData.title
                        MouseArea { anchors.fill: parent; onClicked: sheet.lyricsSong = index }
                    }
                }
                Rectangle {
                    x: 180; width: parent.width - 180; height: parent.height
                    radius: Theme.c.fieldRadius
                    color: Theme.c.fieldBg
                    border.width: 1; border.color: Theme.c.fieldBorder
                    Flickable {
                        id: lyricFlick
                        anchors.fill: parent; anchors.margins: 8
                        contentHeight: lyricEdit.contentHeight
                        clip: true
                        TextEdit {
                            id: lyricEdit
                            width: lyricFlick.width
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                            color: Theme.c.fieldText
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                            text: (editor.songs[sheet.lyricsSong] || {}).lyrics || ""
                            onTextChanged: if (activeFocus) editor.setForSong(sheet.lyricsSong, "lyrics", text)
                        }
                    }
                }
            }

            // ---- Loudness ----
            Column {
                visible: sheet.tab === "loudness"
                width: parent.width
                spacing: 8
                Text {
                    width: parent.width; wrapMode: Text.WordWrap
                    text: qsTr("Zirah Audio measures how loud each song is (the EBU R128 way) and writes it into the files as ReplayGain, so songs, and whole albums, play at an even loudness here and in other players.")
                    color: Tokens.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    text: qsTr("Now: song %1 · album %2").arg(editor.loudness.track || qsTr("not measured")).arg(editor.loudness.album || qsTr("not measured"))
                    color: Tokens.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
                PageButton {
                    primary: true
                    enabled: !editor.busy
                    text: editor.busy ? qsTr("Measuring %1 of %2…").arg(editor.done).arg(editor.count) : qsTr("Even out loudness")
                    onClicked: editor.evenLoudness()
                }
            }

            Rectangle {
                readonly property string summary: sheet.demoSummary !== "" ? sheet.demoSummary : editor.loudnessSummary
                visible: summary !== ""
                width: parent.width; height: okText.implicitHeight + 18
                radius: Tokens.r
                color: Tokens.okSoft
                border.width: 1; border.color: Tokens.mono ? "#000000" : Qt.rgba(22 / 255, 163 / 255, 74 / 255, 0.35)
                PathIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.4; path: Icons.check; color: Tokens.ok }
                Text {
                    id: okText
                    x: 38; width: parent.width - 50
                    anchors.verticalCenter: parent.verticalCenter
                    wrapMode: Text.WordWrap
                    textFormat: Text.StyledText
                    text: "<b>" + qsTr("Loudness measured") + "</b> · " + parent.summary + qsTr(", written as ReplayGain tags")
                    color: Tokens.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            Text {
                visible: editor.error !== ""
                width: parent.width; wrapMode: Text.WordWrap
                text: editor.error
                color: Tokens.bad
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
            Item {
                width: parent.width; height: 34
                Text {
                    width: parent.width - buttons.width - 16
                    anchors.verticalCenter: parent.verticalCenter
                    wrapMode: Text.WordWrap
                    text: qsTr("Saved into the files, so phones and other players see the same names.")
                    color: Tokens.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Row {
                    id: buttons
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    PageButton { text: qsTr("Cancel"); onClicked: sheet.close() }
                    PageButton {
                        primary: true
                        text: editor.count === 1 ? qsTr("Save") : qsTr("Save %1 songs").arg(editor.count)
                        enabled: editor.dirty
                        onClicked: if (editor.save()) sheet.close()
                    }
                }
            }
        }

        // Choosing a picture for the cover
        Rectangle {
            id: pictures
            visible: false
            anchors.fill: parent
            radius: Tokens.r
            color: Theme.t.popSolid
            Text { x: 20; y: 18; text: qsTr("Choose a picture"); color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold }
            GridView {
                id: pictureList
                x: 20; y: 50
                width: parent.width - 40; height: parent.height - 100
                clip: true
                cellWidth: width / 4; cellHeight: cellWidth + 22
                delegate: Item {
                    required property var modelData
                    width: pictureList.cellWidth; height: pictureList.cellHeight
                    Image {
                        x: 4; width: parent.width - 8; height: width
                        source: modelData.url
                        sourceSize: Qt.size(160, 160)
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                    }
                    Text {
                        x: 4; y: parent.width - 4; width: parent.width - 8; elide: Text.ElideMiddle
                        text: modelData.name; color: Tokens.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Use %1 as the cover").arg(modelData.name)
                    Accessible.onPressAction: { editor.setArtFile(modelData.path); pictures.visible = false }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { editor.setArtFile(modelData.path); pictures.visible = false } }
                }
            }
            PageButton { anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 16; text: qsTr("Cancel"); onClicked: pictures.visible = false }
        }
    }
}
