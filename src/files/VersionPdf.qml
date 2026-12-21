import QtQuick
import Zirah.Ui

// A PDF's pages, one under the other (Zirah's safe reader draws them).
Rectangle {
    id: pdf
    property string path: ""
    property int pages: 0
    property string name: ""
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    color: mono ? t.cBg : t.dark ? "#14171C" : "#DDE1E7"
    radius: t.appRadius === 0 ? 0 : 4
    border.width: 1
    border.color: mono ? t.cText : t.panelBorder
    clip: true
    Accessible.role: Accessible.Document
    Accessible.name: name
    ListView {
        id: list
        anchors.fill: parent; anchors.margins: 1
        topMargin: 12; bottomMargin: 12; spacing: 10
        model: pdf.path ? pdf.pages : 0
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        delegate: Item {
            id: leaf
            required property int index
            readonly property int wide: list.width - 28
            width: list.width
            height: page.status === Image.Ready && page.implicitWidth > 0 ? Math.round(wide * page.implicitHeight / page.implicitWidth) : Math.round(wide * 1.414)
            Rectangle {
                x: 14; width: leaf.wide; height: parent.height
                color: "#FFFFFF"
                Image {
                    id: page
                    anchors.fill: parent
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                    sourceSize.width: Math.round(width * Screen.devicePixelRatio)
                    source: "image://page/" + leaf.index + "/" + encodeURIComponent(pdf.path)
                }
            }
        }
    }
    ScrollBar { flickable: list; anchors.right: parent.right; y: 2; height: parent.height - 4 }
}
