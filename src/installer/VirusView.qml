import QtQuick
import Zirah.Ui
import Zirah.Installer

// A program from the internet that's on the list of known viruses (the board
// VirusAround, "A known virus"): it hasn't been opened, installing it isn't
// offered any more, and nothing is deleted without its person. Then, once
// it's locked away, where it is.
FocusScope {
    id: view
    required property var info
    property bool away: false               // it's locked away
    signal closeRequested()
    signal chosen(string way)                 // lock, once
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var v: Installer.virus || ({})
    readonly property var hue: Look.hue(away ? "#4F46E5" : "#DC2626")
    readonly property string file: v.file || info.name || ""
    property string pick: "lock"
    property bool doubt: false
    implicitHeight: hero.height + col.implicitHeight + 18 + 18
    focus: true
    Keys.onEscapePressed: view.closeRequested()
    Keys.onReturnPressed: view.go()
    Keys.onUpPressed: view.pick = "lock"
    Keys.onDownPressed: if (Installer.onceOffered) view.pick = "once"
    function go() { if (view.away) view.closeRequested(); else view.chosen(view.pick) }

    Rectangle {
        id: hero
        width: parent.width; height: Math.max(152, heroWords.implicitHeight + 32)
        radius: view.c.square ? 0 : view.t.panelRadius || 0; bottomLeftRadius: 0; bottomRightRadius: 0
        color: view.hue.bg
        clip: true
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.hue.border }
        Professor { id: prof; x: 18; anchors.bottom: parent.bottom; anchors.bottomMargin: 1; width: 142; height: 142; move: view.away ? "happy" : "surprised" }
        Column {
            id: heroWords
            anchors { left: prof.right; leftMargin: 18; right: parent.right; rightMargin: 22; verticalCenter: parent.verticalCenter }
            spacing: 6
            Text { width: parent.width; wrapMode: Text.Wrap; text: view.away ? qsTr("It’s locked away") : qsTr("Don’t open this one"); color: view.away ? view.hue.ink : Look.bad; font.family: view.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
            Text {
                width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; lineHeight: 1.2
                text: view.away ? qsTr("Nobody can open it, and after 30 days it’s deleted. It hasn’t been opened here.") : qsTr("%1 is a known virus. It hasn’t been opened.").arg(view.file)
                color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13.5)
            }
        }
    }
    Column {
        id: col
        x: 22; y: hero.height + 18
        width: parent.width - 44
        spacing: 12
        Item {
            id: facts
            visible: !view.away
            // (the virus's whole name, and the tags under it when both don't fit in a line)
            readonly property bool apart: listed.implicitWidth + 10 + tags.width > width
            width: parent.width; height: apart ? listed.implicitHeight + 8 + 24 : Math.max(listed.implicitHeight, 24)
            Text { id: listed; y: facts.apart ? 0 : (parent.height - height) / 2; width: facts.apart ? parent.width : implicitWidth; elide: Text.ElideMiddle; textFormat: Text.PlainText; text: qsTr("Listed as %1").arg(view.v.name || ""); color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5) }
            Row {
                id: tags
                x: facts.apart ? 0 : parent.width - width
                y: parent.height - 24
                spacing: 8
                Repeater {
                    model: [{ w: view.v.system || "", bad: false }, { w: view.v.does || "", bad: view.v.test !== true }].filter(x => x.w !== "")
                    delegate: Rectangle {
                        required property var modelData
                        readonly property var h: Look.hue(modelData.bad ? "#DC2626" : "#64748B")
                        width: tagText.implicitWidth + 20; height: 24; radius: view.c.square ? 0 : 12
                        color: h.bg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        Text { id: tagText; anchors.centerIn: parent; text: modelData.w; color: h.ink; font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    }
                }
            }
        }
        Column {
            visible: !view.away
            width: parent.width
            spacing: 10
            Repeater {
                model: [{ id: "lock", title: qsTr("Lock it away"), text: qsTr("Sealed for 30 days, then deleted."), first: true }]
                       .concat(Installer.onceOffered ? [{ id: "once", title: qsTr("Open just this once anyway"), text: qsTr("Without the internet, and without your files."), first: false }] : [])
                delegate: Rectangle {
                    id: way
                    required property var modelData
                    readonly property bool on: view.pick === modelData.id
                    width: parent.width; height: Math.max(58, wayWords.implicitHeight + 22)
                    radius: view.c.square ? 0 : 10
                    color: on ? Look.accentSoft : view.c.card
                    border.width: on ? 2 : 1; border.color: on ? Look.ring : view.c.cardBorder
                    Rectangle {
                        x: 15; anchors.verticalCenter: parent.verticalCenter
                        width: 18; height: 18; radius: 9
                        color: way.on ? Look.accent : view.c.bg
                        border.width: way.on ? 0 : 1.5; border.color: Look.mono ? Look.ink : view.c.muted
                        Rectangle { visible: way.on; anchors.centerIn: parent; width: 7; height: 7; radius: 3.5; color: view.c.mono ? Look.paper : "#FFFFFF" }
                    }
                    Column {
                        id: wayWords
                        anchors { left: parent.left; leftMargin: 45; right: chip.visible ? chip.left : parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        spacing: 1
                        Text { width: parent.width; wrapMode: Text.Wrap; text: way.modelData.title; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: way.modelData.text; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    SuggestedChip { id: chip; visible: way.modelData.first; anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter } }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { view.pick = way.modelData.id; view.forceActiveFocus() } }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.title
                    Accessible.description: modelData.text
                    Accessible.checked: on
                    Accessible.onPressAction: view.pick = modelData.id
                }
            }
        }
        Text {
            visible: view.doubt || view.away
            width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.2
            text: view.away ? qsTr("You’ll find it in Security Center › Viruses › Locked away, where it can be put back if the list was wrong.")
                            : qsTr("Lists are wrong sometimes, and mistakes are often put right within a day. Lock it away and check it again tomorrow, or ask whoever made it. Security Center puts it back if you’re sure.")
            color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Text { visible: Installer.error !== ""; width: parent.width; wrapMode: Text.Wrap; text: Installer.error; color: Look.bad; font.family: view.t.font; font.pixelSize: Theme.fs(12) }
        Item {
            width: parent.width; height: 34
            Text {
                visible: !view.away && !view.doubt
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Is the list wrong?")
                color: Look.accent; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                font.underline: doubtMouse.containsMouse || activeFocus
                activeFocusOnTab: true
                Keys.onReturnPressed: view.doubt = true
                Keys.onSpacePressed: view.doubt = true
                Accessible.role: Accessible.Button; Accessible.name: text; Accessible.onPressAction: view.doubt = true
                MouseArea { id: doubtMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: view.doubt = true }
            }
            Row {
                anchors { right: parent.right; bottom: parent.bottom }
                spacing: 8
                PushButton { visible: !view.away; text: qsTr("Cancel"); onClicked: view.closeRequested() }
                PushButton {
                    primary: true
                    enabled: view.away || view.v.busy !== true
                    text: view.away ? qsTr("Done") : view.v.busy === true ? qsTr("One moment…") : view.pick === "once" ? qsTr("Open just this once") : qsTr("Lock it away")
                    onClicked: view.go()
                }
            }
        }
    }
}
