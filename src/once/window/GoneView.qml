import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Once

// It's gone: what went with it, the files it made that may be wanted, and,
// for a program, installing it for real.
FocusScope {
    id: view
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var s: Once.state
    readonly property var made: s.made || []
    readonly property int programs: (s.programs || []).length
    readonly property int sites: (s.tried || []).length
    signal closeRequested()
    implicitHeight: col.implicitHeight + 40
    focus: true
    Keys.onEscapePressed: view.closeRequested()
    Keys.onReturnPressed: view.closeRequested()
    Keys.onEnterPressed: view.closeRequested()

    Column {
        id: col
        x: 22; y: 20
        width: parent.width - 44
        spacing: 14

        Row {
            width: parent.width
            spacing: 12
            OnceIcon { id: pic; size: 44; kind: view.s.kind || ""; source: view.s.icon || "" }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - pic.width - 12
                spacing: 2
                Text {
                    width: parent.width; wrapMode: Text.WrapAtWordBoundaryOrAnywhere; maximumLineCount: 3; elide: Text.ElideRight
                    text: qsTr("%1 is gone").arg(view.s.title || "")
                    textFormat: Text.PlainText
                    color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Its locker was thrown away when it closed, %1").arg(Once.time(view.s.ended || 0))
                    color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }

        // What went → nothing left
        Row {
            id: went
            width: parent.width
            spacing: 8
            readonly property real cell: (width - 40 - 150 - 2 * 8 - 3 * 6) / 4
            property real captions: 0   // the tallest of the four: some languages need two lines
            Row {
                spacing: 6
                Repeater {
                    model: [{ v: Once.size((view.s.written || {}).bytes || 0), l: qsTr("written") },
                            { v: String((view.s.written || {}).files || 0), l: qsTr("files") },
                            { v: String(view.programs), l: qsTr("programs") },
                            { v: String(view.sites), l: qsTr("sites tried") }]
                    delegate: Rectangle {
                        id: cell
                        required property var modelData
                        width: went.cell; height: nothing.height
                        radius: Look.rowRadius
                        color: Look.noneBg
                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        Column {
                            anchors.centerIn: parent
                            width: parent.width - 8
                            spacing: 2
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: cell.modelData.v; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 10 }
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: cell.modelData.l; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11)
                                   wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; onImplicitHeightChanged: went.captions = Math.max(went.captions, implicitHeight) }
                        }
                    }
                }
            }
            Item {
                width: 40; height: nothing.height
                LayoutMirroring.enabled: false
                Shape {
                    preferredRendererType: Shape.CurveRenderer
                    anchors.centerIn: parent
                    width: 40; height: 20
                    transform: Scale { origin.x: 20; xScale: Qt.application.layoutDirection === Qt.RightToLeft ? -1 : 1 }
                    ShapePath {
                        strokeColor: view.c.text; strokeWidth: 2; fillColor: "transparent"
                        capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        PathSvg { path: "M4 10h30 M27 4l7 6-7 6" }
                    }
                }
            }
            Rectangle {
                id: nothing
                width: 150; height: Math.max(nothingWords.implicitHeight, nothingTitle.implicitHeight + 2 + went.captions) + 18
                radius: Look.rowRadius
                color: Look.okBg
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                Column {
                    id: nothingWords
                    anchors.centerIn: parent
                    width: parent.width - 8
                    spacing: 2
                    Text { id: nothingTitle; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("Nothing"); color: Look.okInk; font.family: view.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold }
                    Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: qsTr("left on this computer"); color: Look.okInk; font.family: view.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
        }

        Text {
            visible: view.made.length > 0
            width: parent.width; wrapMode: Text.Wrap
            text: view.made.length === 1 ? qsTr("It made a file you may want") : qsTr("It made files you may want")
            color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
        }
        ListView {
            id: list
            visible: view.made.length > 0
            width: parent.width
            height: Math.min(contentHeight, 3 * 60 + 36)   // (a bit of the fourth shows: there is more)
            spacing: 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: view.made
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property bool warn: modelData.check === "warn"
                readonly property bool kept: Once.kept[modelData.name] !== undefined
                width: list.width
                height: Math.max(52, rowWords.implicitHeight + 20)
                radius: Look.rowRadius
                color: view.c.card
                border.width: 1; border.color: Look.mono ? Look.ink : view.c.cardBorder
                PathIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 20; lineWidth: 1.9; path: row.warn ? Look.icons.warn : Look.icons.doc; color: row.warn ? Look.warnInk : view.c.text }
                Column {
                    id: rowWords
                    anchors { left: parent.left; leftMargin: 42; right: keepButton.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    spacing: 1
                    Text { width: parent.width; elide: Text.ElideMiddle; text: row.modelData.name; textFormat: Text.PlainText; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: Once.size(row.modelData.bytes) + " · " + row.modelData.text; textFormat: Text.PlainText; color: row.warn ? Look.warnInk : view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                PushButton {
                    id: keepButton
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    height: 28; padding: 12; fontSize: 12.5
                    text: row.kept ? qsTr("Show in Downloads") : qsTr("Keep in Downloads")
                    onClicked: row.kept ? Once.showKept(row.modelData.name) : Once.keep(row.modelData.name)
                }
            }
        }

        Item {
            visible: view.s.installable === true
            width: parent.width; height: Math.max(52, realWords.implicitHeight + 20)
            DashedBox { anchors.fill: parent }
            Column {
                id: realWords
                anchors { left: parent.left; leftMargin: 12; right: installButton.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                spacing: 1
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Liked it? Install %1 for real").arg(view.s.title || ""); textFormat: Text.PlainText; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("With the Installer, in its own walls, kept in Apps"); color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            PushButton {
                id: installButton
                anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                height: 28; padding: 12; fontSize: 12.5
                text: qsTr("Install…")
                property string command: visible ? "install" : ""     // (only while it's showing: the list is the window's step's)
                onClicked: Once.install()
            }
        }

        Text {
            visible: Once.problem !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: Once.problem
            textFormat: Text.PlainText
            color: view.c.bad; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        }

        Item {
            width: parent.width; height: Math.max(32, stays.implicitHeight)
            Text {
                id: stays
                anchors { left: parent.left; right: doneButton.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                wrapMode: Text.Wrap
                textFormat: Text.StyledText
                text: qsTr("What it tried stays in %1 for 30 days.").arg("<a href=\"settings\">" + qsTr("Security Center") + "</a>")
                linkColor: Look.onceInk
                onLinkActivated: Once.openSettings()
                color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
                HoverHandler { cursorShape: stays.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
            }
            PushButton {
                id: doneButton
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                height: 32; padding: 18; primary: true
                text: qsTr("Done")
                onClicked: view.closeRequested()
            }
        }
    }
}
