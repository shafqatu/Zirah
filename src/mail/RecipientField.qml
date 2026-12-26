import QtQuick
import Zirah.Ui
import Zirah.Mail
import "Icons.js" as Icons

// Addresses as chips. With encryption on, each chip says whether Mail has
// that person's certificate: a lock when it does, a warning when it doesn't.
Item {
    id: field
    property var addresses: []          // "Name <email>" strings
    property bool encrypt: false
    property var plainFor: []           // lower-case addresses that go without encryption
    property int revision: 0            // bumped when certificates may have changed
    property string name: ""
    signal edited(var list)
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    readonly property alias inputItem: input
    implicitHeight: Math.max(28, flow.implicitHeight)

    // Address completion: Contacts first, then people you've written to (Calendar and Contacts'
    // service answers; Mail may only ask "who matches this", 8 at most, and nothing is looked up online)
    property var suggestions: []
    property int pick: 0
    property string asked: ""
    function suggest() {
        const text = input.text.trim()
        if (text.length < 1 || /[,;<]/.test(text)) { suggestions = []; return }
        asked = text
        Mail.complete(text, function (list) { if (input.text.trim() === field.asked) { field.suggestions = list || []; field.pick = 0 } })
    }
    function choose(i) {
        const p = suggestions[i]
        if (!p) return
        suggestions = []
        input.text = ""
        field.edited(field.addresses.concat([p.name ? p.name + " <" + p.email + ">" : p.email]))
    }

    function commit() {
        const text = input.text.trim()
        if (text === "") return
        const parts = text.split(/[,;\n]+/).map(s => s.trim()).filter(s => s !== "")
        input.text = ""
        field.edited(field.addresses.concat(parts))
    }
    function removeAt(i) {
        const list = field.addresses.slice()
        list.splice(i, 1)
        field.edited(list)
    }

    // Empty space puts the cursor in the field
    MouseArea { anchors.fill: parent; cursorShape: Qt.IBeamCursor; onClicked: input.forceActiveFocus() }

    Flow {
        id: flow
        width: parent.width
        spacing: 6
        Repeater {
            model: field.addresses
            delegate: Rectangle {
                id: chip
                required property string modelData
                required property int index
                readonly property var info: field.revision >= 0 ? Mail.recipientInfo(modelData) : ({})
                readonly property bool plain: field.plainFor.indexOf(String(info.email || "").toLowerCase()) >= 0
                // ok: lock; warn: no certificate yet; bad: not an address
                readonly property string state_: !info.valid || !!info.problem ? "bad"
                                                : (field.encrypt && !plain ? (info.hasCert ? "ok" : "warn") : "none")
                readonly property color tone: state_ === "bad" ? field.c.bad : (state_ === "warn" ? field.c.warn : field.c.ok)
                height: 24
                width: chipRow.implicitWidth + 18
                radius: field.c.square ? 0 : 12
                color: field.c.mono ? Theme.t.cBg
                       : (state_ === "warn" || state_ === "bad" ? Qt.rgba(tone.r, tone.g, tone.b, 0.1) : field.c.segBg)
                border.width: field.c.mono || state_ === "warn" || state_ === "bad" ? 1 : 0
                border.color: field.c.mono ? Theme.t.cText : Qt.rgba(tone.r, tone.g, tone.b, 0.4)
                Accessible.role: Accessible.StaticText
                Accessible.name: (info.display || modelData) + (state_ === "ok" ? qsTr(", will be encrypted")
                                                               : state_ === "warn" ? qsTr(", no certificate yet") : "")
                Row {
                    id: chipRow
                    x: 9; anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    PathIcon {
                        id: stateIcon
                        visible: chip.state_ !== "none"
                        anchors.verticalCenter: parent.verticalCenter
                        size: 12; lineWidth: 2.4
                        path: chip.state_ === "ok" ? Icons.lock : Icons.alert
                        color: field.c.mono ? Theme.t.cText : chip.tone
                        HoverHandler { id: stateHover }
                        HoverTip {
                            target: stateIcon; hovered: stateHover.hovered
                            text: chip.state_ === "ok" ? qsTr("Will be encrypted")
                                : chip.state_ === "warn" ? qsTr("No certificate yet") : String(chip.info.problem || "")
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: chip.info.display || chip.modelData
                        color: field.c.text
                        font.family: field.t.font; font.pixelSize: Theme.fs(12)
                    }
                    PathIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 10; lineWidth: 2.4
                        path: Icons.close
                        color: field.c.muted
                        MouseArea {
                            id: removeChip
                            anchors.fill: parent; anchors.margins: -5
                            hoverEnabled: true
                            onClicked: field.removeAt(chip.index)
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Remove %1").arg(chip.info.display || chip.modelData)
                        }
                        HoverTip { target: removeChip; hovered: removeChip.containsMouse; text: qsTr("Remove") }
                    }
                }
            }
        }
        TextInput {
            id: input
            width: field.addresses.length ? Math.min(220, flow.width) : flow.width
            height: 24
            verticalAlignment: TextInput.AlignVCenter
            color: field.c.text
            selectionColor: field.c.accent
            selectedTextColor: "#FFFFFF"
            selectByMouse: true
            clip: true
            font.family: field.t.font; font.pixelSize: Theme.fs(13)
            Accessible.name: field.name
            onTextEdited: { if (/[,;]/.test(text)) field.commit(); else field.suggest() }
            onAccepted: { if (field.suggestions.length) field.choose(field.pick); else field.commit() }
            onActiveFocusChanged: if (!activeFocus) { if (!suggestPop.hovered) { field.suggestions = []; field.commit() } }
            Keys.onPressed: (e) => {
                if (field.suggestions.length && (e.key === Qt.Key_Down || e.key === Qt.Key_Up)) {
                    field.pick = (field.pick + (e.key === Qt.Key_Down ? 1 : field.suggestions.length - 1)) % field.suggestions.length
                    e.accepted = true
                } else if (field.suggestions.length && e.key === Qt.Key_Tab) {
                    field.choose(field.pick)
                    e.accepted = true
                } else if (field.suggestions.length && e.key === Qt.Key_Escape) {
                    field.suggestions = []
                    e.accepted = true
                } else if (e.key === Qt.Key_Backspace && text === "" && field.addresses.length > 0) {
                    field.removeAt(field.addresses.length - 1)
                    e.accepted = true
                } else if (e.key === Qt.Key_Space && text.indexOf("@") > 0 && text.indexOf("<") < 0 && text.indexOf("\"") < 0) {
                    field.commit()
                    e.accepted = true
                }
            }
        }
    }

    Rectangle {
        id: suggestPop
        property bool hovered: popHover.hovered
        visible: field.suggestions.length > 0 && input.activeFocus
        z: 200
        x: Math.min(input.x, Math.max(0, field.width - width)); y: field.height + 4
        width: Math.min(420, Math.max(300, field.width * 0.7))
        height: popCol.implicitHeight + 12
        radius: field.c.square ? 0 : 10
        color: field.c.mono ? "#FFFFFF" : Theme.t.popSolid
        border.width: 1; border.color: field.c.mono ? "#000000" : field.c.divider
        HoverHandler { id: popHover }
        Column {
            id: popCol
            x: 6; y: 6
            width: parent.width - 12
            Repeater {
                model: field.suggestions
                delegate: Rectangle {
                    id: sug
                    required property var modelData
                    required property int index
                    width: popCol.width; height: 40
                    radius: field.c.square ? 0 : 6
                    color: index === field.pick ? (field.c.mono ? "#000000" : Qt.rgba(field.c.accent.r, field.c.accent.g, field.c.accent.b, 0.14)) : "transparent"
                    readonly property color ink: index === field.pick && field.c.mono ? "#FFFFFF" : field.c.text
                    Rectangle {
                        x: 6; anchors.verticalCenter: parent.verticalCenter
                        width: 26; height: 26; radius: 13
                        color: field.c.mono ? "#FFFFFF" : (sug.modelData.tint || "#64748B")
                        border.width: field.c.mono ? 1 : 0; border.color: "#000000"
                        Text { anchors.centerIn: parent; text: sug.modelData.initials || "?"; color: field.c.mono ? "#000000" : "#FFFFFF"; font.family: field.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold }
                    }
                    Column {
                        x: 40; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 40 - side.width - 12
                        Text { width: parent.width; elide: Text.ElideRight; text: sug.modelData.name || sug.modelData.email; color: sug.ink; font.family: field.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: sug.modelData.email + (sug.modelData.source === "written" ? qsTr(" · you wrote to them, not in Contacts") : "")
                            color: sug.ink; opacity: 0.75; font.family: field.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Row {
                        id: side
                        anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        PathIcon { visible: !!sug.modelData.encrypted; size: 12; lineWidth: 2.2; path: Icons.lock; color: field.c.mono ? sug.ink : field.c.ok; anchors.verticalCenter: parent.verticalCenter }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: sug.modelData.source === "written" ? qsTr("Written to") : (sug.modelData.book || ""); color: sug.ink; opacity: 0.7; font.family: field.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                    MouseArea { anchors.fill: parent; hoverEnabled: true; onEntered: field.pick = sug.index; onClicked: field.choose(sug.index) }
                    Accessible.role: Accessible.ListItem
                    Accessible.name: (sug.modelData.name || "") + " " + sug.modelData.email
                }
            }
            Text {
                width: parent.width; topPadding: 6; bottomPadding: 2; leftPadding: 6
                wrapMode: Text.Wrap
                text: qsTr("From Contacts and people you’ve written to · nothing is looked up online")
                color: field.c.muted; font.family: field.t.font; font.pixelSize: Theme.fs(10.5)
            }
        }
    }
}
