import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The list under the top bar's "Just this once" pill (OnceLight.qml, the board
// OnceKinds "Several at once"): each throwaway locker that's open, how long
// it has been and whether it's online. A click on one opens what it has done
// (OncePanel.qml); "Throw away" closes it. The names come from the files that
// were opened, so they're plain text; the pictures are by kind, never the
// file's own: the shell doesn't read a picture from something opened this way.
Item {
    id: list
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: t.dark === true
    readonly property color link: mono ? t.text : t.accent
    readonly property real ir: c.square ? 0 : 8
    // As wide as a row's second line at its longest needs in the person's language, within
    // the screen (so it never changes while it's open); longer than that, the line wraps
    readonly property string longest: {
        const pick = (a, b) => a.length > b.length ? a : b
        return [qsTr("Zirah Office"), qsTr("just opened"), pick(qsTr("online, this once"), qsTr("no internet"))].join(" · ")
    }
    TextMetrics { id: wide; text: list.longest; font.family: list.t.font; font.pixelSize: Theme.fs(11.5) }
    TextMetrics { id: awayWide; text: qsTr("Throw away"); font.family: list.t.font; font.pixelSize: Theme.fs(12) }
    width: Math.max(420, Math.min(Math.ceil(wide.advanceWidth + awayWide.advanceWidth) + 116, 620, Screen.width - 14))
    height: col.implicitHeight + 16
    focus: true
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Just this once, open now")

    // A kind's colours: its hue, as the boards draw it in each look
    readonly property var glyphs: ({
        windows: { hue: "#2563EB", d: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z" },
        linux: { hue: "#EA580C", d: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z" },
        document: { hue: "#1D4ED8", d: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6" },
        link: { hue: "#7C3AED", d: "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1" }
    })
    function mix(a, b, part) { return Qt.tint(a, Qt.alpha(b, part)) }
    function inkOf(h) {
        return mono ? t.text : dark ? mix(h, "#FFFFFF", 0.45) : t.style === "unix" ? mix(h, "#1F2330", 0.45) : t.style === "gray" ? mix(h, "#000000", 0.35) : mix(h, "#0F172A", 0.3)
    }
    function softOf(h) {
        return mono ? t.popSolid : dark ? Qt.alpha(h, 0.24) : t.style === "unix" ? mix(h, "#D3D6DE", 0.78) : t.style === "gray" ? mix(h, "#FFFFFF", 0.8) : mix(h, "#FFFFFF", 0.85)
    }
    function whatOf(l) {
        const parts = l.app ? [l.app] : []
        if (l.state === "closing" || l.busy === "throw") parts.push(qsTr("closing…"))
        else if (l.state === "starting") parts.push(qsTr("opening…"))
        else parts.push(Once.ageText(l.started || 0, Once.now) || qsTr("just opened"), l.online ? qsTr("online, this once") : qsTr("no internet"))
        return parts.join(" · ")
    }

    Column {
        id: col
        x: 8; y: 8
        width: parent.width - 16
        spacing: 4

        Text {
            leftPadding: 8; topPadding: 6; bottomPadding: 4
            width: parent.width
            elide: Text.ElideRight
            text: qsTr("Open just this once")
            // (the dark glossy looks are lighter up here)
            color: list.t.gloss && list.dark ? list.mix(list.t.muted, list.t.text, 0.65) : list.t.muted
            font.family: list.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        }
        Flickable {
            width: parent.width
            height: Math.min(rows.implicitHeight, 8 * 52)
            contentHeight: rows.implicitHeight
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            clip: interactive
            Column {
                id: rows
                width: parent.width
                spacing: 4
                Repeater {
                    model: Once.ids
                    Item {
                        id: row
                        required property string modelData
                        readonly property var l: Once.lockers[modelData] || ({})
                        readonly property var glyph: list.glyphs[l.kind] || list.glyphs.document
                        readonly property bool going: l.state === "closing" || l.busy === "throw"
                        // The rows are made again when one goes: a click meant for the one that
                        // was here a moment ago does nothing
                        readonly property double since: Date.now()
                        function open() { if (!going) Once.openPanel(modelData) }
                        width: rows.width; height: Math.max(48, words.implicitHeight + 14)
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Button
                        Accessible.name: (l.title || "") + ", " + list.whatOf(l)
                        Keys.onReturnPressed: open()
                        Keys.onSpacePressed: open()
                        Rectangle {
                            anchors.fill: parent
                            radius: list.ir
                            color: hover.hovered ? list.t.hover : "transparent"
                            border.width: row.activeFocus ? 2 : 0; border.color: list.c.accent
                        }
                        HoverHandler { id: hover }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: row.open() }
                        Rectangle {
                            id: box
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            width: 32; height: 32; radius: list.c.square ? 0 : 4
                            color: list.softOf(row.glyph.hue)
                            border.width: list.mono ? 1 : 0; border.color: list.t.text
                            PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2; path: row.glyph.d; color: list.inkOf(row.glyph.hue) }
                        }
                        Column {
                            id: words
                            anchors { left: box.right; leftMargin: 10; right: away.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                            spacing: 1
                            Text {
                                width: parent.width; elide: Text.ElideMiddle; textFormat: Text.PlainText
                                text: (row.l.kind === "document" || row.l.kind === "link" ? row.l.name : row.l.title) || ""
                                color: list.t.text; font.family: list.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; textFormat: Text.PlainText
                                text: list.whatOf(row.l)
                                color: list.t.muted; font.family: list.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        PushButton {
                            id: away
                            anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                            height: 26; padding: 10; fontSize: 12
                            enabled: !row.going
                            text: qsTr("Throw away")
                            Accessible.name: qsTr("Throw %1 away").arg(row.l.title || "")
                            onClicked: if (Date.now() - row.since > 400) Once.throwAway(row.modelData)
                        }
                    }
                }
            }
        }
        Rectangle { x: 6; width: parent.width - 12; height: 1; color: list.t.divider }
        Item {
            width: parent.width
            height: Math.max(note.implicitHeight, all.implicitHeight) + 12
            Text {
                id: note
                anchors { left: parent.left; leftMargin: 8; right: all.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                wrapMode: Text.WordWrap
                text: qsTr("Logging out throws them all away too")
                color: list.t.muted; font.family: list.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                id: all
                anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                text: qsTr("Throw all away")
                color: list.link; font.family: list.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                font.underline: allArea.containsMouse
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: text
                Keys.onReturnPressed: Once.throwAllAway()
                Keys.onSpacePressed: Once.throwAllAway()
                Rectangle {
                    visible: all.activeFocus
                    anchors.fill: parent; anchors.margins: -4
                    radius: list.c.square ? 0 : 5
                    color: "transparent"; border.width: 2; border.color: list.c.accent
                }
                MouseArea {
                    id: allArea
                    anchors.fill: parent; anchors.margins: -6
                    hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: Once.throwAllAway()
                }
            }
        }
    }
}
