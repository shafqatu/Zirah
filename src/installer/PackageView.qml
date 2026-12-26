import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Installer

// The package's window: the app beside Applications, with an arrow between
// them that says where it goes (the Debian apps box, or the Fedora box).
// Dragging the app onto Applications (or Install…) goes on to the question;
// opening the package installs nothing. Every package can also be opened just
// this once (src/once), which is picked first for one from the internet; a
// single-file app shows both ways as cards.
FocusScope {
    id: view
    required property var info
    property var box: ({})
    signal askRequested()
    signal closeRequested()
    signal onceRequested()
    readonly property bool single: info.kind === "appimage"
    readonly property bool boxed: info.kind === "deb" || info.kind === "rpm" || single
    readonly property var boxHue: Look.hue(box.hue || "#BE123C")
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string name: info.name || ""
    readonly property color ink: c.mono ? c.text : c.accent
    readonly property color accent: c.accent
    implicitHeight: col.implicitHeight + 22 + 18
    focus: true
    readonly property bool onceFirst: Installer.onceSuggested
    Keys.onReturnPressed: view.go()
    Keys.onEnterPressed: view.go()
    function go() { if (view.onceFirst) view.onceRequested(); else view.askRequested() }
    Keys.onEscapePressed: view.closeRequested()

    Column {
        id: col
        x: 26; y: 22
        width: parent.width - 52
        spacing: 4

        Item {
            width: parent.width; height: 140
            Row {
                anchors.centerIn: parent
                spacing: 8
                // The app
                Column {
                    spacing: 8
                    Item {
                        id: appSlot
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 88; height: 88
                        PackageIcon {
                            anchors.fill: parent
                            size: 88
                            source: view.info.icon || ""
                            opacity: grab.drag.active ? 0.35 : 1
                        }
                        MouseArea {
                            id: grab
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.OpenHandCursor
                            drag.target: ghost
                            drag.threshold: 4
                            onPressed: {
                                const p = appSlot.mapToItem(view, 0, 0)
                                ghost.x = p.x
                                ghost.y = p.y
                            }
                            onReleased: if (grab.drag.active && view.overTarget()) view.askRequested()
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Drag %1 to Applications").arg(view.name)
                        }
                        HoverTip { target: grab; hovered: grab.containsMouse && !grab.drag.active; text: qsTr("Drag %1 to Applications").arg(view.name) }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(implicitWidth, 150)
                        elide: Text.ElideRight
                        text: view.name
                        color: view.c.text
                        font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                }
                // The arrow, and where it goes
                Item {
                    width: 168; height: 88
                    Rectangle {
                        visible: view.boxed
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 60
                        width: pillRow.implicitWidth + 12; height: 20
                        radius: view.c.square ? 0 : 10
                        color: view.boxHue.bg
                        border.width: 1; border.color: view.boxHue.border
                        Row {
                            id: pillRow
                            anchors.centerIn: parent
                            spacing: 5
                            BoxTag { anchors.verticalCenter: parent.verticalCenter; size: 13; letter: view.box.letter || "D"; hue: view.box.hue || "#BE123C" }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Into the %1").arg(view.box.title || qsTr("Debian apps box"))
                                color: view.boxHue.ink
                                font.family: view.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                            }
                        }
                    }
                Shape {
                    preferredRendererType: Shape.CurveRenderer
                    x: 39
                    y: 44 - 12
                    width: 90; height: 24
                    ShapePath {
                        strokeColor: view.ink
                        strokeWidth: 3
                        fillColor: "transparent"
                        strokeStyle: ShapePath.DashLine
                        dashPattern: [2, 2.33]
                        capStyle: ShapePath.RoundCap
                        joinStyle: ShapePath.RoundJoin
                        PathSvg { path: "M4 12h78 M72 4l10 8l-10 8" }
                    }
                }
                }
                // Applications
                Column {
                    spacing: 8
                    Item {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 88; height: 88
                        Rectangle {   // lit while the app is over it
                            visible: dropTarget.containsDrag
                            anchors.fill: parent; anchors.margins: -6
                            radius: view.c.square ? 0 : 14
                            color: view.c.mono ? view.c.bg : Qt.rgba(view.accent.r, view.accent.g, view.accent.b, 0.12)
                            border.width: 2; border.color: view.ink
                        }
                        Shape {
                            preferredRendererType: Shape.CurveRenderer
                            anchors.centerIn: parent
                            width: 84; height: 70
                            ShapePath {
                                strokeColor: view.t.folderStroke; strokeWidth: 1; fillColor: view.t.folderC1
                                PathSvg { path: "M4 12a6 6 0 0 1 6-6h20l6 7h38a6 6 0 0 1 6 6v41a6 6 0 0 1-6 6H10a6 6 0 0 1-6-6z" }
                            }
                            ShapePath {
                                strokeColor: view.t.folderStroke; strokeWidth: 1; fillColor: view.t.folderC2
                                PathSvg { path: "M4 22h76v38a6 6 0 0 1-6 6H10a6 6 0 0 1-6-6z" }
                            }
                            ShapePath {
                                strokeColor: view.c.mono ? Look.ink : "transparent"; strokeWidth: 1
                                fillColor: view.c.mono ? Look.paper : Qt.rgba(1, 1, 1, 0.9)
                                PathSvg { path: "M30 34h8v8h-8z M46 34h8v8h-8z M30 48h8v8h-8z M46 48h8v8h-8z" }
                            }
                        }
                        DropArea {
                            id: dropTarget
                            anchors.fill: parent; anchors.margins: -16
                            keys: ["application/x-zirah-package"]
                        }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("Applications")
                        color: view.c.text
                        font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                }
            }
        }

        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: view.single ? qsTr("%1 runs in the %2, with the same walls.").arg(view.name).arg(view.box.title || qsTr("Debian apps box"))
                              : qsTr("Drag %1 to Applications to install it.").arg(view.name)
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(14)
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: (view.single ? [view.name + (view.info.version ? " " + view.info.version : ""), qsTr("single-file app"), view.info.sizeText || ""]
                               : [view.info.version ? qsTr("Version %1").arg(view.info.version) : "", view.info.sizeText || ""])
                  .concat([qsTr("not from Zirah Store")]).filter(s => s !== "").join(" · ")
            color: view.c.muted
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }
        // Where it came from (Downloads' and browsers' marks)
        Item { width: 1; height: 2 }
        OriginLine { centered: true }
        Item { visible: virusLine.visible; width: 1; height: 4 }
        VirusLine { id: virusLine }
        Item { width: 1; height: 10 }
        // Where it goes, in plain words
        Rectangle {
            visible: view.boxed && !view.single
            width: parent.width
            height: whereCol.implicitHeight + 20
            radius: view.c.square ? 0 : 8
            color: view.boxHue.bg
            border.width: 1; border.color: view.boxHue.border
            BoxTag { x: 12; y: 11; size: 20; letter: view.box.letter || "D"; hue: view.box.hue || "#BE123C" }
            Column {
                id: whereCol
                x: 42; y: 10
                width: parent.width - 54
                spacing: 2
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("It goes into the %1").arg(view.box.title || qsTr("Debian apps box"))
                    color: view.boxHue.ink
                    font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: view.info.kind === "rpm"
                          ? qsTr("Another Linux, %1, walled from Zirah’s system. Apps in it see your visible folders, never hidden settings or other apps’ data.").arg(view.box.os || "Fedora")
                          : qsTr("Another %1, walled from Zirah’s system. Apps in it see your visible folders, never hidden settings or other apps’ data.").arg(view.box.os || "Debian 13")
                    color: view.c.mono ? Look.ink : view.boxHue.text
                    font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
        // A single-file app: once, or kept
        Row {
            visible: view.single
            width: parent.width
            spacing: 10
            Repeater {
                model: [{ key: "once", d: Look.icons.hourglass, title: qsTr("Open just this once"),
                          text: qsTr("In a locker of its own: no internet, no other files of yours. Gone when you close it.") },
                        { key: "keep", d: Look.icons.apps, title: qsTr("Keep in Apps"),
                          text: qsTr("Puts it in Applications, search and the dock, with the %1 badge. Only for you; an administrator’s password is asked.").arg(view.box.letter || "D") }]
                delegate: Rectangle {
                    id: way
                    required property var modelData
                    readonly property bool keep: modelData.key === "keep"
                    readonly property bool on: keep !== view.onceFirst
                    width: (parent.width - 10) / 2
                    height: Math.max(78, wayCol.implicitHeight + 20)
                    radius: view.c.square ? 0 : 9
                    color: on ? Look.accentSoft : view.c.card
                    border.width: on ? 1.5 : 1; border.color: on ? Look.ring : view.c.cardBorder
                    PathIcon { x: 11; y: 12; size: 15; lineWidth: 2.2; path: way.modelData.d; color: way.on ? Look.accent : view.c.muted }
                    Column {
                        id: wayCol
                        x: 33; y: 10
                        width: parent.width - 43
                        spacing: 3
                        Text { width: parent.width; wrapMode: Text.Wrap; text: way.modelData.title; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        SuggestedChip { visible: !way.keep && view.onceFirst }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: way.modelData.text; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: way.keep ? view.askRequested() : view.onceRequested() }
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.title
                }
            }
        }
        Text {
            visible: Installer.error !== ""
            width: parent.width
            topPadding: 6
            wrapMode: Text.Wrap
            text: Installer.error
            color: view.c.bad
            font.family: view.t.font; font.pixelSize: Theme.fs(12)
        }
        Item { width: 1; height: 12 }
        Item {
            width: parent.width; height: 30
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton { text: qsTr("Close"); onClicked: view.closeRequested() }
                PushButton { visible: !view.onceFirst && Installer.onceOffered; text: qsTr("Open just this once"); onClicked: view.onceRequested() }
                PushButton { text: view.single ? qsTr("Keep in Apps") : qsTr("Install…"); primary: !view.onceFirst; onClicked: view.askRequested() }
                PushButton { visible: view.onceFirst; text: qsTr("Open just this once"); primary: true; onClicked: view.onceRequested() }
            }
        }
    }

    // Is the dragged app over Applications? (by position, whatever order
    // the drag's events come in)
    function overTarget() {
        if (dropTarget.containsDrag) return true
        const c = ghost.mapToItem(dropTarget, ghost.width / 2, ghost.height / 2)
        return c.x >= 0 && c.y >= 0 && c.x <= dropTarget.width && c.y <= dropTarget.height
    }

    // The app on its way to Applications
    PackageIcon {
        id: ghost
        size: 88
        visible: grab.drag.active
        source: view.info.icon || ""
        Drag.active: grab.drag.active
        Drag.keys: ["application/x-zirah-package"]
        Drag.hotSpot.x: width / 2
        Drag.hotSpot.y: height / 2
    }
}
