import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "Paint.js" as Paint
import "AccountsParts.js" as P

// Accounts' top card: this computer wired to every account it reaches, each
// with a mark for what it brings (Mail, Calendar, Contacts); one that needs
// you hangs on a dashed orange wire. Beside it the counts, and the way to
// "Where it goes" and "How it works".
PageHero {
    id: hero
    property var accounts: []
    property int mailCount: 0
    property int calendarCount: 0
    property int peopleCount: 0
    property int driveCount: 0          // cloud drives in Files (src/clouds)
    property var drives: []
    signal where()
    signal how()
    readonly property var hp: Paint.hue(hue, t, c)
    readonly property var warnHue: Paint.hue("#D97706", t, c)
    readonly property var shown: accounts.slice(0, 5)
    readonly property int extra: Math.max(0, accounts.length - shown.length)

    Row {
        width: parent.width
        spacing: 22

        // ---- the picture
        Item {
            id: pic
            width: Math.min(520, Math.round(hero.width * 0.56))
            readonly property int rows: Math.max(1, hero.shown.length + (hero.extra ? 1 : 0))
            readonly property real rowH: 36
            height: Math.max(150, rows * rowH + 8)
            readonly property real pillX: 176
            readonly property real midY: height / 2
            function rowY(i) { return (height - rows * rowH) / 2 + i * rowH + rowH / 2 }

            // The wires (drawn first, under the boxes)
            Repeater {
                model: pic.rows
                delegate: Shape {
                    id: wire
                    required property int index
                    readonly property var a: hero.shown[index] || null
                    readonly property bool bad: a !== null && (a.status === "needs" || a.status === "error")
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: hero.c.mono ? hero.c.text : (wire.bad ? hero.warnHue.mid : hero.hp.line)
                        strokeWidth: 2
                        fillColor: "transparent"
                        strokeStyle: wire.bad || wire.a === null ? ShapePath.DashLine : ShapePath.SolidLine
                        dashPattern: [3, 3]
                        capStyle: ShapePath.RoundCap
                        startX: 118; startY: pic.midY
                        PathCubic {
                            x: pic.pillX; y: pic.rowY(index)
                            control1X: 150; control1Y: pic.midY
                            control2X: 146; control2Y: pic.rowY(index)
                        }
                    }
                }
            }

            // This computer
            Rectangle {
                id: me
                x: 0; y: pic.midY - height / 2
                width: 118; height: 96
                radius: hero.c.square ? 0 : 14
                color: hero.c.mono ? hero.c.bg : (hero.t.dark ? Paint.alpha("#FFFFFF", 0.1) : "#FFFFFF")
                border.width: hero.c.mono ? 2 : 1
                border.color: hero.c.mono ? hero.c.text : hero.hp.border
                Column {
                    anchors.centerIn: parent
                    spacing: 6
                    PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 30; lineWidth: 1.9; color: hero.c.mono ? hero.c.text : hero.hp.ink; path: P.icon.computer }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("This computer")
                        color: hero.c.text; font.family: hero.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                }
            }

            // Each account, with what it brings
            Repeater {
                model: hero.shown
                delegate: Rectangle {
                    id: pill
                    required property var modelData
                    required property int index
                    readonly property var a: modelData
                    readonly property bool bad: a.status === "needs" || a.status === "error"
                    readonly property var k: P.kind(a.kind)
                    x: pic.pillX; y: pic.rowY(index) - height / 2
                    width: pic.width - pic.pillX
                    height: 28
                    radius: hero.c.square ? 0 : 8
                    color: bad ? (hero.c.mono ? hero.c.bg : hero.warnHue.soft)
                               : (hero.c.mono ? hero.c.bg : hero.t.dark ? Paint.alpha("#FFFFFF", 0.08) : Paint.alpha("#FFFFFF", 0.85))
                    border.width: 1
                    border.color: bad ? (hero.c.mono ? hero.c.text : hero.warnHue.line) : (hero.c.mono ? hero.c.text : hero.c.cardBorder)
                    NetIconBox { id: kindBox; x: 5; anchors.verticalCenter: parent.verticalCenter; width: 20; glyph: 12; hue: pill.k.hue; path: pill.k.d }
                    Text {
                        anchors.left: kindBox.right; anchors.leftMargin: 7
                        anchors.right: marks.left; anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        text: P.accountTitle(pill.a, P.driveOf(pill.a, hero.drives))
                        elide: Text.ElideMiddle
                        color: hero.c.text; font.family: hero.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                    }
                    Row {
                        id: marks
                        anchors.right: parent.right; anchors.rightMargin: 5
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Repeater {
                            model: P.parts.filter((p) => p.id === "mail" ? (pill.a.mail && pill.a.mail.present && pill.a.mail.on)
                                                                         : (pill.a[p.id] && pill.a[p.id].on))
                            delegate: Rectangle {
                                id: mark
                                required property var modelData
                                readonly property var ph: Paint.hue(modelData.hue, hero.t, hero.c)
                                width: 18; height: 18
                                radius: hero.c.square ? 0 : 5
                                color: hero.c.mono ? hero.c.text : ph.soft
                                PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.2; color: hero.c.mono ? hero.c.bg : parent.ph.ink; path: modelData.d }
                                Accessible.role: Accessible.StaticText
                                Accessible.name: qsTranslate("Accounts", modelData.label)
                                HoverHandler { id: markHover }
                                HoverTip { target: mark; hovered: markHover.hovered; text: qsTranslate("Accounts", mark.modelData.label) }
                            }
                        }
                    }
                }
            }
            // More than fit, or none yet
            Rectangle {
                visible: hero.extra > 0 || hero.shown.length === 0
                x: pic.pillX; y: pic.rowY(hero.shown.length) - height / 2
                width: pic.width - pic.pillX; height: 28
                radius: hero.c.square ? 0 : 8
                color: "transparent"
                border.width: 1
                border.color: hero.c.mono ? hero.c.text : hero.hp.border
                Text {
                    anchors.centerIn: parent
                    text: hero.shown.length === 0 ? qsTr("No accounts yet: add one") : qsTr("and %n more", "", hero.extra)
                    color: hero.c.muted; font.family: hero.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        // ---- what it means, and the counts
        Column {
            width: parent.width - pic.width - parent.spacing
            anchors.verticalCenter: pic.verticalCenter
            spacing: 10
            Text {
                text: qsTr("ONE SET OF ACCOUNTS")
                color: hero.c.mono ? hero.c.text : hero.hp.ink
                font.family: hero.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("Mail, Calendar, Contacts and Files all use these. Add an account once; turn each part on or off.")
                color: hero.c.text; font.family: hero.t.font; font.pixelSize: Theme.fs(13)
            }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: [[hero.mailCount, hero.mailCount === 1 ? qsTr("mail account") : qsTr("mail accounts")],
                            [hero.calendarCount, hero.calendarCount === 1 ? qsTr("calendar") : qsTr("calendars")],
                            [hero.peopleCount, hero.peopleCount === 1 ? qsTr("person") : qsTr("people")],
                            [hero.driveCount, hero.driveCount === 1 ? qsTr("drive") : qsTr("drives")]]
                    delegate: Rectangle {
                        required property var modelData
                        width: Math.max(62, statCol.implicitWidth + 20); height: statCol.implicitHeight + 14
                        radius: hero.c.square ? 0 : 9
                        color: hero.c.mono ? hero.c.bg : hero.t.dark ? Paint.alpha("#FFFFFF", 0.08) : Paint.alpha("#FFFFFF", 0.75)
                        border.width: 1
                        border.color: hero.c.mono ? hero.c.text : hero.c.cardBorder
                        Column {
                            id: statCol
                            x: 10; anchors.verticalCenter: parent.verticalCenter
                            Text { text: String(modelData[0]); color: hero.c.text; font.family: hero.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.Bold }
                            Text { text: modelData[1]; color: hero.c.muted; font.family: hero.t.font; font.pixelSize: Theme.fs(11) }
                        }
                    }
                }
            }
            Row {
                spacing: 16
                Repeater {
                    model: [[qsTr("Where it goes ›"), "where"], [qsTr("How it works ›"), "how"]]
                    delegate: Text {
                        required property var modelData
                        text: modelData[0]
                        color: hero.c.mono ? hero.c.text : hero.hp.ink
                        font.family: hero.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        font.underline: linkMouse.containsMouse || hero.c.mono
                        Accessible.role: Accessible.Link
                        Accessible.name: modelData[0]
                        MouseArea {
                            id: linkMouse
                            anchors.fill: parent; anchors.margins: -4
                            hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: modelData[1] === "where" ? hero.where() : hero.how()
                        }
                    }
                }
            }
        }
    }
}
