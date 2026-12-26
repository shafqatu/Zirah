import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Screenshot

// After the shot: the picture at the bottom right for 5 seconds (longer while
// the pointer is on it), with Edit, Copy text, Pin and Show in Files, and the
// picture itself to drag into any app as a file.
//
// A layer surface per screen, made once at its final size and kept mapped
// (see Overlay.qml); hidden, it is transparent and takes no input. Its
// namespace starts "zirah-capture-hidden", so the next screenshot doesn't
// have the last one's thumbnail in it.
Window {
    id: win
    required property var modelData
    screen: modelData
    property bool permanentLayer: true
    readonly property string output: modelData.name
    readonly property var t: Theme.t
    readonly property var th: ScreenshotApp.thumb
    readonly property bool shown: th.shown === true && th.output === output
    readonly property bool ready: th.ready === true
    readonly property int pad: 16                 // room for the shadow
    width: 316 + 2 * pad
    height: 420                                   // the card with Send to Whiteboard, and its shadow
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    title: qsTr("Screenshot taken")

    // Above the dock when it is at the bottom, beside it when it is on the right
    readonly property int bottomMargin: Appearance.dockPosition === "bottom" ? 96 : 8
    readonly property int rightMargin: Appearance.dockPosition === "right" ? 96 : 8

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorBottom | Layer.AnchorRight, 0, Layer.KeyboardNone,
                    "zirah-capture-hidden-thumbnail", 0, rightMargin, bottomMargin, 0)
        updateInput()
        visible = true
        ScreenshotApp.paintWhole(win)
    }
    onBottomMarginChanged: Layer.setMargins(win, 0, rightMargin, bottomMargin, 0)
    onRightMarginChanged: Layer.setMargins(win, 0, rightMargin, bottomMargin, 0)
    function updateInput() {
        Layer.setInputRects(win, shown ? [Qt.rect(card.x, card.y, card.width, card.height)] : [])
    }
    onShownChanged: {
        updateInput()
        if (shown) repaint.kick()
    }
    Repainter { id: repaint }

    Item {
        id: card
        x: win.pad + (win.shown ? 0 : 40)
        width: 316
        height: col.implicitHeight + 24
        y: win.height - win.pad - height
        opacity: win.shown ? (dragArea.drag.active ? 0.35 : 1) : 0
        Behavior on x { NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
        onHeightChanged: win.updateInput()
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Screenshot taken")

        Glass { anchors.fill: parent; kind: "pop"; fill: Look.panel }
        // Holding the pointer over it keeps it
        HoverHandler {
            onHoveredChanged: ScreenshotApp.thumbAction(hovered ? "hold" : "release")
        }

        Column {
            id: col
            x: 12; y: 12
            width: card.width - 24
            spacing: 10

            // The picture: drag it out as a file
            Rectangle {
                id: picBox
                width: parent.width
                height: 168
                radius: Look.square ? 0 : 4
                color: Look.previewBg
                clip: true
                Image {
                    id: pic
                    anchors.fill: parent
                    anchors.margins: 1
                    fillMode: Image.PreserveAspectFit
                    source: win.shown ? "image://shot/thumb?" + win.th.gen : ""
                    sourceSize.width: 600
                    cache: false
                    smooth: true
                }
                Rectangle {
                    anchors.fill: parent
                    radius: parent.radius
                    color: "transparent"
                    border.width: 1
                    border.color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.15)
                }
                Item {
                    id: dragItem
                    width: 1; height: 1
                    Drag.dragType: Drag.Automatic
                    Drag.supportedActions: Qt.CopyAction
                    Drag.proposedAction: Qt.CopyAction
                    Drag.mimeData: ({ "text/uri-list": win.ready ? win.th.url : "" })
                    Drag.active: dragArea.drag.active
                    Drag.hotSpot.x: 88
                    Drag.hotSpot.y: 55
                    Drag.onDragFinished: (action) => { if (action !== Qt.IgnoreAction) ScreenshotApp.thumbAction("dropped") }
                }
                MouseArea {
                    id: dragArea
                    anchors.fill: parent
                    enabled: win.ready
                    cursorShape: win.ready ? Qt.OpenHandCursor : Qt.ArrowCursor
                    drag.target: dragItem
                    drag.threshold: 6
                    // The drag picture is made as the press starts, so it's ready when the drag is
                    onPressed: dragFace.grabToImage((r) => dragItem.Drag.imageSource = r.url)
                    onReleased: { dragItem.x = 0; dragItem.y = 0 }
                    onDoubleClicked: ScreenshotApp.thumbAction("edit")
                }
                // Close
                Item {
                    anchors.right: parent.right; anchors.top: parent.top
                    anchors.margins: 6
                    width: 24; height: 24
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Close the thumbnail")
                    Rectangle {
                        anchors.fill: parent
                        radius: Look.square ? 0 : 12
                        color: closeMouse.containsMouse ? Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.85) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.7)
                    }
                    PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 3; path: "M6 6l12 12 M18 6L6 18"; color: "#FFFFFF" }
                    MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: ScreenshotApp.thumbAction("close") }
                    HoverTip { target: closeMouse; hovered: closeMouse.containsMouse; text: qsTr("Close the thumbnail") }
                }
            }

            Column {
                width: parent.width
                spacing: 3
                Text {
                    width: parent.width
                    text: win.th.name || ""
                    elide: Text.ElideMiddle
                    color: win.t.text
                    font.family: win.t.font
                    font.pixelSize: Theme.fs(13)
                    font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: {
                        if (win.th.error) return win.th.error
                        if (!win.th.saved) return qsTr("Copied, not saved")
                        const where = qsTr("Saved in %1").arg(win.th.folder || "")
                        return win.th.copied ? where + qsTr(" · copied") : where
                    }
                    color: win.th.error ? win.t.danger : win.t.muted
                    font.family: win.t.font
                    font.pixelSize: Theme.fs(12)
                }
            }

            Grid {
                width: parent.width
                columns: 4
                spacing: 6
                Repeater {
                    model: [
                        { id: "edit", label: qsTr("Edit"), icon: "M4 20h4L19 9l-4-4L4 16z M13.5 6.5l4 4" },
                        { id: "text", label: qsTr("Copy text"), icon: "M4 9V4h5 M15 4h5v5 M20 15v5h-5 M9 20H4v-5 M9 9h6 M12 9v7" },
                        { id: "pin", label: qsTr("Pin"), icon: "M9 4h6l-1 6 3 3H7l3-3z M12 13v7" },
                        win.th.saved ? { id: "show", label: qsTr("Show"), icon: "M3 6h6l2 2h10v11H3z" }
                                     : { id: "save", label: qsTr("Save"), icon: "M12 4v12 M7 11l5 5 5-5 M5 20h14" }
                    ]
                    delegate: Item {
                        id: act
                        required property var modelData
                        width: (col.width - 18) / 4
                        height: 48
                        opacity: win.ready ? 1 : 0.5
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.label
                        Rectangle {
                            anchors.fill: parent
                            radius: Look.btnR
                            border.width: 1
                            border.color: win.t.sBorder
                            gradient: Gradient {
                                GradientStop { position: 0; color: win.t.sBg }
                                GradientStop { position: 1; color: win.t.sBg2 }
                            }
                            Rectangle {
                                anchors.fill: parent; radius: parent.radius
                                color: actMouse.pressed ? win.t.press : (actMouse.containsMouse ? win.t.hover : "transparent")
                            }
                        }
                        Column {
                            anchors.centerIn: parent
                            spacing: 4
                            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 16; lineWidth: 2; path: act.modelData.icon; color: win.t.sText }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: act.modelData.label
                                color: win.t.sText
                                font.family: win.t.font
                                font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        MouseArea {
                            id: actMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: win.ready
                            onClicked: ScreenshotApp.thumbAction(act.modelData.id)
                        }
                    }
                }
            }

            // When the Whiteboard app is installed: the picture onto a board
            Item {
                visible: ScreenshotApp.whiteboardAvailable
                width: parent.width
                height: 30
                opacity: win.ready ? 1 : 0.5
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Send to Whiteboard")
                Rectangle {
                    anchors.fill: parent
                    radius: Look.btnR
                    border.width: 1
                    border.color: win.t.sBorder
                    gradient: Gradient {
                        GradientStop { position: 0; color: win.t.sBg }
                        GradientStop { position: 1; color: win.t.sBg2 }
                    }
                    Rectangle {
                        anchors.fill: parent; radius: parent.radius
                        color: wbMouse.pressed ? win.t.press : (wbMouse.containsMouse ? win.t.hover : "transparent")
                    }
                }
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    PathIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 15; lineWidth: 2
                        path: "M3 4h18v12H3z M8 20l4-4 4 4 M7 12l3-3 2 2 4-4"
                        color: win.t.sText
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Send to Whiteboard")
                        color: win.t.sText
                        font.family: win.t.font
                        font.pixelSize: Theme.fs(12)
                    }
                }
                MouseArea { id: wbMouse; anchors.fill: parent; hoverEnabled: true; enabled: win.ready; onClicked: ScreenshotApp.thumbAction("whiteboard") }
            }

            Text {
                text: qsTr("Goes away in 5 s. Drag it into any app.")
                color: win.t.muted
                font.family: win.t.font
                font.pixelSize: Theme.fs(11.5)
            }
        }
    }

    // What the drag shows: the picture tilted, with a + (it adds a copy where it lands).
    // Off to the side, only ever rendered for the drag.
    Item {
        id: dragFace
        x: -400
        width: 176; height: 110
        Rectangle {
            anchors.centerIn: parent
            width: 172; height: 106
            rotation: -3
            color: "#FFFFFF"
            Image {
                anchors.fill: parent; anchors.margins: 2
                source: pic.source
                fillMode: Image.PreserveAspectCrop
                sourceSize.width: 400
                cache: false
            }
            Rectangle {
                x: parent.width - 13; y: -9
                width: 22; height: 22; radius: 11
                color: Look.mono ? "#000000" : win.t.okDot
                border.width: 2; border.color: "#FFFFFF"
                Text { anchors.centerIn: parent; text: "+"; color: "#FFFFFF"; font.pixelSize: 16; font.weight: Font.Bold }
            }
        }
    }
}
