import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App

// "Open this website in Firefox?": a link clicked in the editor, asked in
// Zirah's look before anything leaves the editor's walls (the board "Code
// stays off, links ask first").
Window {
    id: win
    width: 470; height: card.implicitHeight
    minimumWidth: 420
    visible: true
    color: "transparent"
    flags: Qt.Dialog | Qt.FramelessWindowHint
    title: Ask.mail ? qsTr("Write an email?") : qsTr("Open this website?")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: "Basic" }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool square: t.appRadius === 0
    property string problem: ""

    Rectangle {
        id: card
        anchors.fill: parent
        implicitHeight: col.implicitHeight + 40
        radius: win.square ? 0 : 14
        color: win.t.popSolid
        border.width: 1
        border.color: win.t.style === "mono" ? "#000000" : win.t.popBorder
        Column {
            id: col
            x: 20; y: 20
            width: parent.width - 40
            spacing: 12
            Row {
                spacing: 12
                Rectangle {
                    width: 36; height: 36; radius: win.square ? 0 : 10
                    color: win.t.style === "mono" ? "#FFFFFF" : Qt.rgba(Qt.color(win.c.accent).r, Qt.color(win.c.accent).g, Qt.color(win.c.accent).b, 0.14)
                    border.width: win.t.style === "mono" ? 1 : 0
                    PathIcon {
                        anchors.centerIn: parent
                        size: 20; lineWidth: 1.8
                        color: win.c.accent
                        path: Ask.mail ? "M3 5h18v14H3z M3 6l9 7 9-7"
                                       : "M12 21a9 9 0 1 0 0-18a9 9 0 1 0 0 18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z"
                    }
                }
                Column {
                    spacing: 2
                    Text {
                        text: Ask.mail ? qsTr("Write an email to %1?").arg(Ask.host) : qsTr("Open this website in Firefox?")
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    }
                    Text {
                        text: qsTr("A link in a document, in LibreOffice")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
            Rectangle {
                width: parent.width
                height: urlText.implicitHeight + 16
                radius: win.square ? 0 : 7
                color: win.t.fieldBg
                border.width: 1; border.color: win.t.fieldBorder
                Text {
                    id: urlText
                    x: 10; y: 8; width: parent.width - 20
                    text: Ask.url
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: 3; elide: Text.ElideRight
                    color: win.t.fieldText; font.family: win.t.monoFont; font.pixelSize: Theme.fs(12)
                }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: Ask.mail ? qsTr("Mail opens with a new message to this address. LibreOffice can't send anything itself.")
                               : qsTr("The words on the page said where this goes; the address above is where it really goes. LibreOffice can't open anything itself: it has no internet, and Zirah asks before any app opens a website.")
                color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                visible: win.problem !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: win.problem
                color: win.t.danger; font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton {
                    id: dontOpen
                    text: qsTr("Don’t open"); onClicked: Qt.quit()
                    HoverHandler { id: dontOpenHover }
                    HoverTip { target: dontOpen; hovered: dontOpenHover.hovered; text: qsTr("Don’t open") + " (Esc)" }
                }
                PushButton {
                    primary: true
                    text: Ask.mail ? qsTr("Write in Mail") : qsTr("Open in Firefox")
                    onClicked: { const why = Ask.open(); if (why === "") Qt.quit(); else win.problem = why }
                }
            }
        }
        MouseArea {
            anchors.fill: parent; z: -1
            onPressed: win.startSystemMove()
        }
    }
    Shortcut { sequence: "Escape"; onActivated: Qt.quit() }
}
