import QtQuick
import Zirah.Ui
import Zirah.Scan
import "Icons.js" as Icons

// Saved (the board's "Saved"): a green card with where the scan went and what
// it is, Open in Zirah Reader, Show in Files and New scan, and its pages under
// it. For Zirah Reader: which PDF they went into, and where.
Rectangle {
    id: done
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var saved: win.scan.saved || ({})
    readonly property string kind: saved.kind || ""
    readonly property color green: c.mono ? "#000000" : c.ok

    function summary() {
        if (kind === "pictures")
            return (saved.pages === 1 ? qsTr("1 picture") : qsTr("%1 pictures").arg(saved.pages)) + " · " + (saved.type === "png" ? "PNG" : "JPEG")
        if (kind === "reader") {
            const where = saved.where === "before" ? qsTr("before page %1").arg(saved.page)
                        : saved.where === "instead" ? qsTr("in place of page %1").arg(saved.page) : qsTr("after page %1").arg(saved.page)
            return win.pagesText(saved.pages) + " · " + where
        }
        return win.pagesText(saved.pages) + (saved.searchable ? " · " + qsTr("text searchable") : "") + (saved.bytes > 0 ? " · " + ScanApp.sizeText(saved.bytes) : "")
    }

    Flickable {
        anchors.fill: parent
        contentHeight: inner.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: inner
            x: 24; y: 24
            width: done.width - 48
            spacing: 22

            Rectangle {
                width: parent.width
                height: card.implicitHeight + 36
                radius: done.c.radius + 2
                color: done.c.mono ? "#FFFFFF" : Qt.rgba(done.c.ok.r, done.c.ok.g, done.c.ok.b, 0.1)
                border.width: done.c.mono ? 2 : 1
                border.color: done.c.mono ? "#000000" : Qt.rgba(done.c.ok.r, done.c.ok.g, done.c.ok.b, 0.45)
                Row {
                    id: card
                    x: 20; y: 18
                    width: parent.width - 40
                    spacing: 16
                    Rectangle {
                        width: 46; height: 46; radius: 23
                        color: done.green
                        PathIcon { anchors.centerIn: parent; size: 24; lineWidth: 3; path: Icons.check; color: "#FFFFFF" }
                    }
                    Column {
                        width: parent.width - 62
                        spacing: 4
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: done.kind === "reader" ? qsTr("Put in “%1”").arg(done.saved.title) : qsTr("Saved in %1").arg(ScanApp.folderLabel(done.saved.folder || ""))
                            color: done.green; font.family: done.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                        Text {
                            visible: done.kind !== "reader"
                            width: parent.width
                            elide: Text.ElideMiddle
                            text: ScanApp.fileName(done.saved.path || "")
                            color: done.c.text; font.family: done.t.font; font.pixelSize: Theme.fs(14)
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: done.summary()
                            color: done.c.muted; font.family: done.t.font; font.pixelSize: Theme.fs(12)
                        }
                        Text {
                            visible: done.kind === "reader"
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: qsTr("Zirah Reader has them now; one Undo there takes them out again.")
                            color: done.c.muted; font.family: done.t.font; font.pixelSize: Theme.fs(12)
                        }
                        Item { width: 1; height: 8 }
                        Flow {
                            width: parent.width
                            spacing: 8
                            PushButton {
                                visible: done.kind === "pdf"
                                primary: true
                                icon: Icons.doc
                                text: qsTr("Open in Zirah Reader")
                                property string command: "openInReader"
                                onClicked: done.win.run(command)
                            }
                            PushButton {
                                visible: done.kind !== "reader"
                                icon: Icons.folder
                                text: qsTr("Show in Files")
                                property string command: "showInFiles"
                                onClicked: done.win.run(command)
                            }
                            PushButton {
                                primary: done.kind !== "pdf"
                                icon: Icons.plus
                                text: qsTr("New scan")
                                property string command: "newScan"
                                onClicked: done.win.run(command)
                            }
                        }
                    }
                }
            }

            Text {
                text: ScanSession.count === 1 ? qsTr("Its page") : qsTr("Its %1 pages").arg(ScanSession.count)
                color: done.c.muted; font.family: done.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Flow {
                width: parent.width
                spacing: 14
                Repeater {
                    model: ScanSession
                    Item {
                        required property string url
                        required property int number
                        width: 96; height: 150
                        Rectangle {
                            width: 96; height: 130
                            color: "#FFFFFF"
                            border.width: 1; border.color: done.c.mono ? "#000000" : Qt.rgba(0.06, 0.09, 0.16, 0.12)
                            Image { anchors.fill: parent; anchors.margins: 1; source: url; fillMode: Image.PreserveAspectFit; asynchronous: true }
                            Rectangle {
                                anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: -6
                                width: 20; height: 20; radius: 10
                                color: done.green
                                border.width: 2; border.color: "#FFFFFF"
                                PathIcon { anchors.centerIn: parent; size: 11; lineWidth: Icons.stroke(size); path: Icons.check; color: "#FFFFFF" }
                            }
                        }
                        Text {
                            anchors.bottom: parent.bottom
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: done.kind === "pictures" ? qsTr("Page %1").arg(number) + (done.saved.type === "png" ? ".png" : ".jpg") : number
                            color: done.c.muted; font.family: done.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
            }
        }
    }
}
