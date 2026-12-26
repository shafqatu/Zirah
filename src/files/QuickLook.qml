import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Files

// Quick Look: Space shows what's chosen, big, without opening an app: a
// picture, a PDF's pages, a text file's text (shown, never run), a video or
// a piece of music playing; for anything else, its kind and size. The arrow
// keys go on to the next item, Enter opens it in its app, Space or Escape
// closes.
Item {
    id: look
    anchors.fill: parent
    visible: false
    z: 105
    required property var host
    property var info: ({})
    signal closed()
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property string kind: info.kind || ""
    readonly property string fileUrl: info.path ? "file://" + info.path.split("/").map(encodeURIComponent).join("/") : ""

    function show(path) {
        if (mediaLoader.item) mediaLoader.item.stop()
        info = FileOps.peek(path)
        visible = true
        card.forceActiveFocus()
    }
    function close() {
        if (!visible) return
        if (mediaLoader.item) mediaLoader.item.stop()
        visible = false
        info = ({})
        closed()
    }
    // Open it in its app (an archive: unpack it, as a double-click does)
    function openIt() {
        const p = info.path
        close()
        host.openPath(p)
    }
    function step(delta) {
        const p = host.stepSelection(delta)
        if (p && p !== info.path) show(p)
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, look.t.dark ? 0.45 : 0.3) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: look.close() }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(parent.width - 60, 1180)
        height: parent.height - 60
        focus: true
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Quick Look: %1").arg(look.info.name || "")
        Keys.onPressed: (e) => {
            if (e.key === Qt.Key_Escape || e.key === Qt.Key_Space) look.close()
            else if (e.key === Qt.Key_Left || e.key === Qt.Key_Up) look.step(-1)
            else if (e.key === Qt.Key_Right || e.key === Qt.Key_Down) look.step(1)
            else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) look.openIt()
            else return
            e.accepted = true
        }
        MouseArea { anchors.fill: parent }   // clicks on the card don't close it

        // ---- what it is ----
        Row {
            id: header
            x: 20; y: 16
            width: parent.width - 40
            height: 44
            spacing: 12
            Item {
                width: 40; height: 40
                anchors.verticalCenter: parent.verticalCenter
                FileIcon {
                    anchors.centerIn: parent
                    kind: look.kind === "folder" ? "folder" : look.kind === "image" ? "image" : look.kind === "archive" ? "pkg" : "doc"
                    scale: 40 / 56
                }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 52 - openButton.width - closeButton.width - 24
                spacing: 2
                Text {
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: look.info.name || ""
                    color: look.t.text
                    font.family: look.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: [look.info.mime, look.info.sizeText,
                           look.kind === "pdf" || look.kind === "office" ? (look.info.pages === 1 ? qsTr("1 page") : qsTr("%1 pages").arg(look.info.pages)) : "",
                           look.info.modified].filter(x => !!x).join(" · ")
                    color: look.t.muted
                    font.family: look.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            FButton {
                id: openButton
                anchors.verticalCenter: parent.verticalCenter
                text: look.kind === "folder" ? qsTr("Open Folder") : look.kind === "archive" ? qsTr("Unpack") : qsTr("Open")
                primary: true
                onClicked: look.openIt()
                HoverHandler { id: openHover }
                HoverTip { target: openButton; hovered: openHover.hovered; text: openButton.text + " (Enter)" }
            }
            Rectangle {
                id: closeButton
                anchors.verticalCenter: parent.verticalCenter
                width: 32; height: 32; radius: look.square ? 0 : 16
                color: closeMouse.containsMouse ? look.t.hover : "transparent"
                PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.2; path: "M6.5 6.5l11 11 M17.5 6.5l-11 11"; color: look.t.text }
                MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: look.close() }
                HoverTip { target: closeButton; hovered: closeMouse.containsMouse; text: qsTr("Close") + " (Esc)" }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Close")
            }
        }

        // ---- the thing itself ----
        Item {
            id: body
            x: 20; y: header.y + header.height + 14
            width: parent.width - 40
            height: parent.height - y - footer.height - 22
            clip: true

            // A picture
            Image {
                anchors.fill: parent
                visible: look.kind === "image"
                // HEIC, raw, PSD and the other rarer kinds come from Zirah Pictures'
                // walled reader (image://thumb), never read inside Files
                source: look.kind !== "image" ? "" : look.info.walled ? "image://thumb/" + look.info.mtime + "/" + encodeURIComponent(look.info.path) : look.fileUrl
                asynchronous: true
                autoTransform: true
                fillMode: Image.PreserveAspectFit
                sourceSize.width: look.info.walled ? 1600 : 2400; sourceSize.height: look.info.walled ? 1600 : 2400
                smooth: true; mipmap: true
            }

            // A PDF: its pages, one under another
            ListView {
                id: pages
                anchors.fill: parent
                visible: look.kind === "pdf" || look.kind === "office"
                model: look.kind === "pdf" || look.kind === "office" ? look.info.pages : 0
                // Office files: the words, laid out by Zirah (not the editor's exact pages)
                header: Rectangle {
                    visible: look.kind === "office"
                    width: pages.width; height: look.kind === "office" ? officeNote.implicitHeight + 18 : 0
                    color: "transparent"
                    Text {
                        id: officeNote
                        y: 4; width: parent.width
                        wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                        text: !look.info.office ? "" : ((look.info.office.macros || 0) > 0 ? qsTr("This file carries macros: Zirah never runs them. ") : "")
                              + ((look.info.office.outsidePictures || []).length > 0 ? qsTr("Its outside pictures aren’t fetched. ") : "")
                              + qsTr("Drawn by Zirah’s sealed reader from the file’s words; the editor shows the exact pages.")
                        color: look.t.muted
                        font.family: look.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                spacing: 16
                clip: true
                cacheBuffer: Math.max(0, height)
                boundsBehavior: Flickable.StopAtBounds
                delegate: Item {
                    required property int index
                    width: pages.width
                    height: page.status === Image.Ready ? page.paintedHeight : pages.width * 1.3 * Math.min(1, 860 / pages.width)
                    Rectangle {   // the paper, with a shadow
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: page.status === Image.Ready ? page.paintedWidth : Math.min(860, pages.width); height: parent.height
                        color: "#FFFFFF"
                        border.width: 1; border.color: look.mono ? "#000000" : Qt.rgba(0, 0, 0, 0.12)
                    }
                    Image {
                        id: page
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(860, pages.width)
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        source: "image://page/" + parent.index + "/" + encodeURIComponent(look.info.path || "")
                        sourceSize.width: Math.round(width * Screen.devicePixelRatio)
                    }
                }
                Text {
                    anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 8
                    visible: (look.kind === "pdf" || look.kind === "office") && look.info.pages > 1
                    text: qsTr("Page %1 of %2").arg(Math.min(look.info.pages, pages.indexAt(10, pages.contentY + pages.height / 2) + 1 || 1)).arg(look.info.pages)
                    color: look.t.muted
                    font.family: look.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            // Text, as it is (never run)
            Rectangle {
                anchors.fill: parent
                visible: look.kind === "text"
                radius: look.square ? 0 : 8
                color: look.mono ? "transparent" : (look.t.dark ? Qt.rgba(0, 0, 0, 0.25) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.035))
                border.width: 1; border.color: look.t.divider
                Flickable {
                    id: textFlick
                    anchors.fill: parent; anchors.margins: 14
                    contentHeight: textBody.height
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    Text {
                        id: textBody
                        width: textFlick.width
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAnywhere
                        text: look.kind === "text" ? (look.info.text || "") + (look.info.cut ? "\n\n" + qsTr("… (the rest isn’t shown here; open it to see it all)") : "") : ""
                        color: look.t.text
                        font.family: look.t.monoFont || "monospace"; font.pixelSize: Theme.fs(12.5)
                    }
                }
                ScrollBar { flickable: textFlick; anchors.right: parent.right; anchors.rightMargin: 2; y: 4; height: parent.height - 8 }
            }

            // An archive: what's inside (Unpack takes it out)
            Rectangle {
                anchors.fill: parent
                visible: look.kind === "archive"
                radius: look.square ? 0 : 8
                color: look.mono ? "transparent" : (look.t.dark ? Qt.rgba(0, 0, 0, 0.2) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.03))
                border.width: 1; border.color: look.t.divider
                readonly property var a: look.info.archive || ({})
                Text {
                    id: archiveSummary
                    x: 14; y: 12
                    width: parent.width - 28
                    elide: Text.ElideRight
                    text: (parent.a.count === 1 ? qsTr("1 item") : qsTr("%1 items").arg(parent.a.count || 0))
                          + (parent.a.size >= 0 ? " · " + qsTr("%1 once unpacked").arg(FileOps.sizeText(parent.a.size || 0)) : " · " + qsTr("one compressed file"))
                          + (parent.a.encrypted ? " · " + qsTr("protected with a password") : "")
                    color: look.t.muted
                    font.family: look.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
                ListView {
                    id: entries
                    x: 8; y: archiveSummary.y + archiveSummary.height + 8
                    width: parent.width - 16; height: parent.height - y - 8
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: look.kind === "archive" ? (parent.a.entries || []) : []
                    delegate: Item {
                        required property var modelData
                        width: entries.width; height: Math.max(26, Theme.fs(12.5) + 12)
                        // how deep it is, from the slashes
                        readonly property int depth: Math.max(0, modelData.name.replace(/\/$/, "").split("/").length - 1)
                        PathIcon {
                            x: 8 + parent.depth * 16; anchors.verticalCenter: parent.verticalCenter
                            size: 14; lineWidth: 1.9
                            path: parent.modelData.dir ? "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z" : "M6 3h9l4 4v14H6z M14 3v5h5"
                            color: look.mono ? look.t.text : (parent.modelData.dir ? look.t.accent : look.t.muted)
                        }
                        Text {
                            x: 30 + parent.depth * 16; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - 90
                            elide: Text.ElideMiddle
                            text: parent.modelData.name.replace(/\/$/, "").split("/").pop()
                            color: look.t.text
                            font.family: look.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                            visible: !parent.modelData.dir && parent.modelData.size >= 0
                            text: FileOps.sizeText(parent.modelData.size)
                            color: look.t.muted
                            font.family: look.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    footer: Text {
                        visible: (look.info.archive || {}).more === true
                        leftPadding: 8; topPadding: 6
                        text: qsTr("… and more")
                        color: look.t.muted
                        font.family: look.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                ScrollBar { flickable: entries; anchors.right: parent.right; anchors.rightMargin: 2; y: entries.y; height: entries.height }
            }

            // Video or music
            Loader {
                id: mediaLoader
                anchors.fill: parent
                active: look.visible && (look.kind === "video" || look.kind === "audio")
                source: "QuickLookMedia.qml"
                onLoaded: { item.video = look.kind === "video"; item.source = look.fileUrl }
            }
            Connections {
                target: look
                function onInfoChanged() { if (mediaLoader.item) { mediaLoader.item.video = look.kind === "video"; mediaLoader.item.source = look.fileUrl } }
            }

            // Anything else: its drawing and a word
            Column {
                anchors.centerIn: parent
                visible: look.kind === "folder" || look.kind === "other"
                spacing: 14
                FileIcon { anchors.horizontalCenter: parent.horizontalCenter; kind: look.kind === "folder" ? "folder" : "doc"; scale: 2.2 }
                Item { width: 1; height: 50 }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: look.kind === "folder" ? qsTr("Press Enter to open the folder.")
                                                 : qsTr("Quick Look can’t show this kind of file. Open it with its app.")
                    color: look.t.muted
                    font.family: look.t.font; font.pixelSize: Theme.fs(13)
                }
            }
        }

        Text {
            id: footer
            x: 20
            anchors.bottom: parent.bottom; anchors.bottomMargin: 12
            text: qsTr("← → the next one · Enter opens it · Space or Esc closes")
            color: look.t.muted
            font.family: look.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
}
