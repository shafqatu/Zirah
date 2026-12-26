import QtQuick
import Zirah.Ui

// The first-start screen's frame (Welcome's, and Install Zirah's when Welcome
// runs it from the install stick): full screen, the theme's wallpaper and the
// window floating on it when there's room (1068 × 742), its shadow (nothing
// else draws one in cage), the title between pinstripes in the classic
// themes, and the power menu in place of window buttons. The steps go down
// the side (sideBar), the page beside them (the content).
Item {
    id: root
    property bool fullScreen: true
    property string title: ""
    property Component sideBar
    property bool powerEnabled: true
    default property alias content: pageArea.data
    signal restartAsked()
    signal powerOffAsked()
    readonly property var t: Theme.t
    anchors.fill: parent

    Wallpaper { anchors.fill: parent; visible: root.fullScreen }

    Item {
        id: frame
        // Full screen: the window floats in the middle when there's room, else fills it
        readonly property bool floating: root.fullScreen && root.width >= 1068 + 48 && root.height >= 742 + 48
        width: floating ? 1068 : parent.width
        height: floating ? 742 : parent.height
        anchors.centerIn: parent
        readonly property real radius: root.fullScreen && !floating ? 0 : root.t.appRadius
        readonly property real gap: root.t.panelGap

        // Its shadow on the wallpaper
        Repeater {
            model: frame.floating && !root.t.hardShadow ? [[28, 0.035], [18, 0.05], [10, 0.07], [4, 0.09]] : []
            delegate: Rectangle {
                required property var modelData
                x: -modelData[0]; y: -modelData[0] + 10
                width: frame.width + 2 * modelData[0]; height: frame.height + 2 * modelData[0]
                radius: frame.radius + modelData[0]
                color: Qt.rgba(0, 0, 0, modelData[1] * (root.t.dark ? 2 : 1))
            }
        }
        Rectangle {
            visible: frame.floating && root.t.hardShadow === true
            x: 6; y: 6; width: frame.width; height: frame.height
            color: root.t.style === "mono" ? "#000000" : Qt.rgba(0, 0, 0, 0.45)
        }

        WindowBackdrop { anchors.fill: parent; radius: frame.radius }

        // The title, and the power menu: there are no window buttons, this is the screen
        Item {
            id: titleBar
            width: parent.width; height: 40
            readonly property bool clear: root.t.titleClear
            Item {
                anchors.fill: parent
                clip: true
                visible: !titleBar.clear
                Rectangle {
                    width: parent.width; height: parent.height + frame.radius
                    radius: frame.radius
                    gradient: Gradient {
                        GradientStop { position: 0; color: root.t.toolGrad.length === 2 ? root.t.toolGrad[0] : root.t.toolBg }
                        GradientStop { position: 1; color: root.t.toolGrad.length === 2 ? root.t.toolGrad[1] : root.t.toolBg }
                    }
                }
            }
            Rectangle { visible: !titleBar.clear; anchors.bottom: parent.bottom; width: parent.width; height: 1; color: root.t.toolBorder }
            Stripes {
                anchors.left: parent.left; anchors.leftMargin: 16
                anchors.right: titleText.left; anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                height: 11
            }
            Stripes {
                anchors.left: titleText.right; anchors.leftMargin: 10
                anchors.right: powerButton.left; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                height: 11
            }
            Text {
                id: titleText
                anchors.centerIn: parent
                text: root.title
                color: titleBar.clear ? root.t.winText : root.t.toolText
                font.family: root.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Rectangle {
                id: powerButton
                anchors.right: parent.right; anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                width: 28; height: 26
                radius: root.t.appRadius === 0 ? 0 : 6
                opacity: root.powerEnabled ? 1 : 0.4
                color: (powerMouse.containsMouse || powerMenu.visible) && root.powerEnabled ? root.t.hover : "transparent"
                PathIcon {
                    anchors.centerIn: parent
                    size: 15; lineWidth: 2.2
                    path: "M12 3v8 M6.4 6.6a8 8 0 1 0 11.2 0"
                    color: titleBar.clear ? root.t.winText : root.t.toolText
                }
                MouseArea {
                    id: powerMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: root.powerEnabled
                    cursorShape: Qt.PointingHandCursor
                    onClicked: powerMenu.visible = !powerMenu.visible
                }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Turn off or restart")
                HoverTip { target: powerButton; hovered: powerMouse.containsMouse && !powerMenu.visible; text: qsTr("Turn off or restart") }
            }
        }
        readonly property real topY: titleBar.height + (root.t.titleClear ? 0 : gap)

        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: frame.topY
            width: 236; height: parent.height - frame.topY - frame.gap
            Loader { anchors.fill: parent; sourceComponent: root.sideBar }
        }

        Panel {
            id: pagePanel
            x: sidePanel.x + sidePanel.width + frame.gap; y: frame.topY
            width: parent.width - x - frame.gap; height: parent.height - frame.topY - frame.gap
            Item { id: pageArea; anchors.fill: parent }
        }

        // Outline: the rounded themes draw their own; nothing else draws one in cage
        Rectangle {
            anchors.fill: parent
            visible: !(root.fullScreen && !frame.floating) && (root.t.appDrawsOutline || frame.floating)
            radius: frame.radius
            color: "transparent"
            border.width: 1
            border.color: root.t.winOutline
        }

        // The power menu
        MouseArea { anchors.fill: parent; visible: powerMenu.visible; onClicked: powerMenu.visible = false }
        Rectangle {
            id: powerMenu
            visible: false
            anchors.right: parent.right; anchors.rightMargin: 10
            y: titleBar.height - 2
            width: 168; height: powerColumn.height + 10
            radius: root.t.appRadius === 0 ? 0 : 8
            color: root.t.popSolid
            border.width: 1; border.color: root.t.popBorder
            Column {
                id: powerColumn
                x: 5; y: 5; width: parent.width - 10
                Repeater {
                    model: [{ label: qsTr("Restart"), d: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v5h-5", act: () => root.restartAsked() },
                            { label: qsTr("Turn off"), d: "M12 3v8 M6.4 6.6a8 8 0 1 0 11.2 0", act: () => root.powerOffAsked() }]
                    delegate: Rectangle {
                        required property var modelData
                        width: parent.width; height: 32
                        radius: root.t.appRadius === 0 ? 0 : 5
                        color: rowMouse.containsMouse ? root.t.hover : "transparent"
                        Row {
                            x: 10; anchors.verticalCenter: parent.verticalCenter
                            spacing: 10
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; path: modelData.d; color: root.t.text }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: root.t.text; font.family: root.t.font; font.pixelSize: Theme.fs(13) }
                        }
                        MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: { powerMenu.visible = false; modelData.act() } }
                    }
                }
            }
        }
    }
}
