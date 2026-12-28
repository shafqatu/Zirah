import QtQuick
import Zirah.Ui
import Zirah.Reader
import "Icons.js" as Icons

// A Markdown file as a reading view, in the theme's type and colours, with
// its pictures. Pictures on the internet wait until you ask for them.
Item {
    id: mdp
    required property var pane
    required property var win
    required property string source
    readonly property alias view: view
    readonly property var t: Theme.t
    readonly property var c: Theme.c

    function scrollTo(y) { flick.contentY = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height), y)) }
    function scrollBy(dy) { scrollTo(flick.contentY + dy) }
    function reveal(y) { if (y < flick.contentY + 20 || y > flick.contentY + flick.height - 60) scrollTo(y - flick.height / 3) }

    Rectangle { anchors.fill: parent; color: mdp.t.cBg }

    // Pictures from the internet: not loaded until asked
    Rectangle {
        id: banner
        readonly property bool shown: view.remoteImageCount > 0 && view.remoteState !== "done"
        visible: shown
        width: parent.width
        height: shown ? Math.max(44, bannerText.implicitHeight + 16) : 0
        color: mdp.t.cSelBg
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: mdp.c.divider }
        PathIcon {
            id: globe
            lineWidth: Icons.stroke(size)
            x: 14; anchors.verticalCenter: parent.verticalCenter
            size: 18; path: Icons.globe; color: mdp.t.cSelText
        }
        Text {
            id: bannerText
            anchors.left: globe.right; anchors.leftMargin: 10
            anchors.right: loadButton.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            text: (view.remoteImageCount === 1 ? qsTr("A picture from the internet isn't shown.") : qsTr("%1 pictures from the internet aren't shown.").arg(view.remoteImageCount))
                  + " " + qsTr("Zirah Reader has no internet, so no website learns you opened this file.")
            color: mdp.t.cSelText; font.family: mdp.t.font; font.pixelSize: Theme.fs(13)
        }
        PushButton {
            id: loadButton
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Open them in Firefox")
            onClicked: {
                // Each picture's address, through zirah-open (which asks Firefox)
                const urls = view.remoteImageUrls().slice(0, 12)
                for (const u of urls) {
                    const err = PdfApp.openUrl(u)
                    if (err !== "") { mdp.win.toast(err); break }
                }
            }
        }
    }

    Item {
        id: area
        anchors.top: banner.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        clip: true

        Flickable {
            id: flick
            anchors.fill: parent
            interactive: false
            contentHeight: Math.max(height, view.contentHeight)
            boundsBehavior: Flickable.StopAtBounds
        }
        MarkdownView {
            id: view
            anchors.fill: parent
            source: mdp.source
            contentY: flick.contentY
            zoom: mdp.pane.zoomPercent
            fontFamily: mdp.t.font
            monoFamily: mdp.t.monoFont
            textColor: mdp.t.cText
            mutedColor: mdp.t.cMuted
            linkColor: mdp.c.accent
            codeBackground: mdp.c.mono ? Theme.t.cBg : mdp.c.segBg
            ruleColor: mdp.c.divider
            readonly property bool strongSelection: mdp.t.appRadius === 0 || mdp.t.style === "gel"
            selectionColor: strongSelection ? mdp.t.cSelBg : Qt.rgba(Qt.color(mdp.c.accent).r, Qt.color(mdp.c.accent).g, Qt.color(mdp.c.accent).b, 0.28)
            selectedTextColor: strongSelection ? mdp.t.cSelText : "transparent"
            // Mono stays black, white and grey
            matchColor: mdp.c.mono ? "#D4D4D4" : "#FDE68A"
            currentMatchColor: mdp.c.mono ? "#A3A3A3" : "#F59E0B"
            Accessible.role: Accessible.Document
            Accessible.name: title
            onLinkActivated: (link) => mdp.win.followLink({ kind: link.startsWith("/") ? "file" : "url", url: link })
            onJumpRequested: (y) => mdp.scrollTo(y)
            onLoaded: mdp.scrollTo(0)
        }
        Text {
            anchors.centerIn: parent
            visible: view.error !== ""
            text: view.error
            color: mdp.t.cMuted; font.family: mdp.t.font; font.pixelSize: Theme.fs(14)
        }
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            target: null
            onWheel: (e) => {
                if (e.modifiers & Qt.ControlModifier) {
                    mdp.pane.zoomBy(e.angleDelta.y > 0 ? 1.1 : 1 / 1.1)
                    return
                }
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                mdp.scrollBy(-dy)
            }
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            onPressed: (e) => {
                const w = mapToItem(mdp.win.frame, e.x, e.y)
                mdp.win.markdownMenu(w.x, w.y)
            }
        }
        ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
    }
}
