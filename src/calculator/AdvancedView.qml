import QtQuick
import Zirah.Ui
import Zirah.Calculator

// The calculator opened up, as two floating panels: the worksheet on the
// left, and Graph, Solve, Units and Programmer on the right, with radians or
// degrees for both.
Item {
    id: adv
    property string tab: "graph"
    property ContextMenu menu: null
    signal simpleClicked()
    signal historyClicked(Item from)
    signal clearAsked()
    signal toast(string text)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property alias worksheet: sheet
    readonly property alias graph: graphPane
    readonly property alias units: unitsPane
    readonly property alias solver: solvePane

    // The worksheet: a panel of its own, with the way back to the keypad and
    // the history on top
    Panel {
        id: sheetPanel
        width: Math.round(Math.min(410, adv.width * 0.40))
        height: parent.height
        Item {
            id: sheetBar
            width: parent.width
            height: 50
            PushButton {
                property string command: "simple"
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("‹ Simple")
                onClicked: adv.simpleClicked()
            }
            PushButton {
                id: historyButton
                property string command: "history"
                anchors.right: parent.right; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("History")
                onClicked: adv.historyClicked(historyButton)
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: adv.c.divider }
        }
        Worksheet {
            id: sheet
            anchors.top: sheetBar.bottom
            anchors.bottom: parent.bottom
            width: parent.width
            menu: adv.menu
            onToast: (text) => adv.toast(text)
            onClearAsked: adv.clearAsked()
        }
    }

    // Graph, Solve, Units and Programmer, with radians or degrees on top
    Panel {
        id: toolsPanel
        anchors.left: sheetPanel.right; anchors.leftMargin: adv.t.panelGap
        anchors.right: parent.right
        height: parent.height

        Item {
            id: toolbar
            width: parent.width
            height: 50
            Segmented {
                id: tabs
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                itemHeight: 28; fontSize: 13
                options: [{ label: qsTr("Graph"), value: "graph" }, { label: qsTr("Solve"), value: "solve" },
                          { label: qsTr("Units"), value: "units" }, { label: qsTr("Programmer"), value: "programmer" }]
                current: adv.tab
                onPicked: (v) => adv.tab = v
                Accessible.name: qsTr("Tools")
            }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Text {
                    visible: Calc.busy
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Working…")
                    color: adv.c.muted
                    font.family: adv.t.font; font.pixelSize: Theme.fs(12)
                }
                PushButton {
                    visible: Calc.busy
                    anchors.verticalCenter: parent.verticalCenter
                    property string command: "stop"
                    implicitHeight: 26; fontSize: 12
                    text: qsTr("Stop")
                    onClicked: Calc.stop()
                }
                Segmented {
                    anchors.verticalCenter: parent.verticalCenter
                    options: [{ label: qsTr("Radians"), value: false }, { label: qsTr("Degrees"), value: true }]
                    current: Calc.degrees
                    onPicked: (v) => Calc.degrees = v
                    Accessible.name: qsTr("Angles")
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: adv.c.divider }
        }

        Item {
            id: pane
            anchors.left: parent.left; anchors.leftMargin: 18
            anchors.right: parent.right; anchors.rightMargin: 18
            anchors.top: toolbar.bottom; anchors.topMargin: 16
            anchors.bottom: parent.bottom; anchors.bottomMargin: 16
            GraphPane { id: graphPane; anchors.fill: parent; visible: adv.tab === "graph" }
            SolvePane { id: solvePane; anchors.fill: parent; visible: adv.tab === "solve" }
            UnitsPane { id: unitsPane; anchors.fill: parent; visible: adv.tab === "units"; onToast: (text) => adv.toast(text) }
            ProgrammerPane { anchors.fill: parent; visible: adv.tab === "programmer" }
        }
    }
}
