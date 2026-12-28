import QtQuick
import Zirah.Ui
import "Icons.js" as Icons

// Open documents as tabs along the bottom, and the status line:
// “Page 2 of 6 · 125% · Saved”.
Rectangle {
    id: bar
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var pane: win.pane
    implicitHeight: Theme.footerHeight   // (every app's footer: the tabs fit it)
    color: "transparent"
    Rectangle { width: parent.width; height: 1; color: bar.c.divider }
    Accessible.role: Accessible.PageTabList

    readonly property string status: {
        const p = win.libraryShown ? null : pane     // (the library over the documents: no page to tell of)
        if (!p || !p.ready) return ""
        if (p.isBook) {
            const v = p.bookView
            return v ? [qsTr("Chapter %1 of %2").arg(v.chapter + 1).arg(p.book.chapterCount), Math.round(v.progress * 100) + "%",
                        win.noteText !== "" ? win.noteText : qsTr("Book, marks kept beside it")].join(" · ") : ""
        }
        const parts = []
        if (p.isPdf) parts.push(qsTr("Page %1 of %2").arg(p.currentPage + 1).arg(p.doc.pageCount))
        parts.push(p.zoomPercent + "%")
        if (p.isPdf) parts.push(win.noteText !== "" ? win.noteText : (p.doc.untitled ? qsTr("Not saved yet") : (p.modified ? qsTr("Edited") : qsTr("Saved"))))
        else parts.push(win.noteText !== "" ? win.noteText : qsTr("Markdown, read only"))
        return parts.join(" · ")
    }

    Flickable {
        id: strip
        x: 8
        width: Math.min(row.width, parent.width - statusText.width - 40)
        height: parent.height
        contentWidth: row.width
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick
        Row {
            id: row
            height: strip.height
            spacing: 2
            Repeater {
                model: bar.win.tabCount
                delegate: Rectangle {
                    id: tab
                    required property int index
                    readonly property var p: bar.win.paneAt(index, bar.win.tabCount)
                    readonly property bool on: bar.win.current === index
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(220, name.implicitWidth + 44)
                    height: Theme.footerHeight - 4
                    radius: bar.c.itemRadius
                    color: on ? bar.t.cSelBg : (tm.containsMouse ? bar.c.hover : "transparent")
                    Accessible.role: Accessible.PageTab
                    Accessible.name: name.text
                    Accessible.checked: on
                    Text {
                        id: name
                        x: 12
                        width: parent.width - 40
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideMiddle
                        text: tab.p ? tab.p.title : ""
                        color: tab.on ? bar.t.cSelText : bar.c.text
                        font.family: bar.t.font; font.pixelSize: Theme.fs(12)
                        font.weight: tab.on ? Font.DemiBold : Font.Normal
                    }
                    MouseArea {
                        id: tm
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                        onClicked: (e) => { if (e.button === Qt.MiddleButton) bar.win.closeTab(tab.index); else { bar.win.current = tab.index; bar.win.showLibrary = false } }
                    }
                    // Close, or a dot for unsaved changes
                    Item {
                        anchors.right: parent.right; anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18; height: 18
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Close “%1”").arg(name.text)
                        Rectangle {
                            anchors.centerIn: parent
                            visible: tab.p !== null && tab.p.modified && !cm.containsMouse
                            width: 8; height: 8; radius: bar.c.square ? 0 : 4
                            color: tab.on ? bar.t.cSelText : bar.c.text
                        }
                        Rectangle {
                            anchors.fill: parent
                            visible: cm.containsMouse
                            radius: bar.c.square ? 0 : 9
                            color: bar.c.hover
                        }
                        PathIcon {
                            anchors.centerIn: parent
                            visible: tab.p !== null && (!tab.p.modified || cm.containsMouse) && (tab.on || tm.containsMouse || cm.containsMouse)
                            size: 11; lineWidth: Icons.stroke(size)
                            path: Icons.close
                            color: tab.on ? bar.t.cSelText : bar.c.text
                        }
                        MouseArea { id: cm; anchors.fill: parent; hoverEnabled: true; onClicked: bar.win.closeTab(tab.index) }
                        // (the shown one's: File › Close, with its keys)
                        HoverTip { target: cm; hovered: cm.containsMouse; command: tab.on ? "close" : ""; text: qsTr("Close “%1”").arg(name.text) }
                    }
                }
            }
            Item {
                id: plus
                property string command: "open"
                // (as high as the tabs: at 26 its hover was cut by the 24-point strip)
                width: 28; height: Theme.footerHeight - 4
                anchors.verticalCenter: parent.verticalCenter
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Open")
                Rectangle { anchors.fill: parent; radius: bar.c.itemRadius; color: pm.containsMouse ? bar.c.hover : "transparent" }
                PathIcon { anchors.centerIn: parent; size: 14; lineWidth: Icons.stroke(size); path: Icons.plus; color: bar.c.text }
                MouseArea { id: pm; anchors.fill: parent; hoverEnabled: true; onClicked: bar.win.run(plus.command) }
                HoverTip { target: plus; hovered: pm.containsMouse; command: plus.command; text: qsTr("Open") }
            }
        }
    }

    Text {
        id: statusText
        anchors.right: parent.right; anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        text: bar.status
        color: bar.c.muted
        font.family: bar.t.font; font.pixelSize: Theme.fs(12)
    }
}
