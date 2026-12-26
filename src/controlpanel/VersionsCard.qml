import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import Zirah.Versions
import "Paint.js" as Paint

// "Older versions on this computer", on Control Panel › Backup: the states of
// files zirah-versiond (src/versions) keeps each time they're saved. On or
// off, how much room they take, for how long, and what's left alone. What
// makes the keeping weaker (off, fewer days, a folder left alone, deleting)
// asks for the person's password, so a program that spoils files can't turn
// it off first. Looking at them and putting one back is in Files.
Card {
    id: card
    property var host
    readonly property var t: Theme.t
    readonly property var st: Versions.status
    readonly property bool known: st.days !== undefined
    readonly property bool on: st.on !== false
    readonly property var alone: st.left || []      // full paths
    readonly property bool narrow: width < 560
    property string why: ""

    Component.onCompleted: Versions.refresh()
    // What's used goes up and down while the card is open
    Timer { interval: 30000; running: card.visible; repeat: true; onTriggered: Versions.refresh() }

    function choose(choice) { why = ""; Versions.setChoice(choice, (w) => card.why = w) }
    function leaveAlone(path) {
        const full = String(path).replace(/^~(?=\/|$)/, Versions.home)
        if (alone.indexOf(full) < 0) choose({ left: alone.concat([full]) })
    }
    function addFolder() {
        host.picker.open(qsTr("Leave a folder alone"), SearchCenter.folderChoices(true).filter((f) => card.alone.indexOf(f.value.replace(/^~(?=\/|$)/, Versions.home)) < 0), "", (v) => card.leaveAlone(v))
    }
    function deleteAll() {
        host.confirm.ask(qsTr("Delete all older versions?"),
                         qsTr("Your files stay as they are now. What they were before goes for good, except what your backup has."),
                         qsTr("Delete All"), () => { card.why = ""; Versions.deleteAll((w) => card.why = w) })
    }

    component Words: Text {
        width: parent ? parent.width : 0
        wrapMode: Text.Wrap
        color: card.c.muted
        font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
    }
    // A line of the card: words on the left, what to do at the right (under them when there's no room)
    component Line: Item {
        id: line
        property string label
        property string hint: ""
        default property alias tool: slot.data
        readonly property bool below: labels.implicitWidth + slot.childrenRect.width + 48 > width
        width: card.width
        height: below ? words.height + slot.childrenRect.height + 30 : Math.max(52, words.height + 20)
        Rectangle { width: parent.width; height: 1; color: card.c.divider }
        Column {
            id: words
            x: 16
            y: line.below ? 11 : (parent.height - height) / 2
            width: parent.width - 32 - (line.below ? 0 : slot.childrenRect.width + 16)
            spacing: 1
            Text { id: labels; width: Math.min(implicitWidth, parent.width); wrapMode: Text.Wrap; text: line.label; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13) }
            Words { visible: line.hint !== ""; text: line.hint; font.pixelSize: Theme.fs(12) }
        }
        Item {
            id: slot
            width: childrenRect.width; height: childrenRect.height
            x: line.below ? 16 : parent.width - width - 16
            y: line.below ? words.y + words.height + 9 : (parent.height - height) / 2
        }
    }

    // ---- what it does, and the switch -------------------------------------------------------
    Item {
        width: card.width
        height: Math.max(title.height, 24) + 30
        Column {
            id: title
            x: 16; y: 15
            width: parent.width - 32 - 56
            spacing: 4
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Older versions on this computer")
                color: card.c.text
                font.family: card.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Words {
                lineHeight: 1.1
                text: card.on ? qsTr("Each time you save, the one before is kept. For mistakes, not for a broken disk: that’s what the backup is for.")
                              : qsTr("New ones aren’t kept now. The ones you have stay until they’re %1 days old.").arg(card.st.days || 30)
            }
        }
        FSwitch {
            anchors.right: parent.right; anchors.rightMargin: 16
            y: 15
            opacity: Versions.asking ? 0.5 : 1
            checked: card.on
            enabled: card.known && !Versions.asking
            // What it shows is what the service says, also when the password isn't given
            // (a click sets `checked` itself, which would leave it there)
            onToggled: (want) => { checked = Qt.binding(() => card.on); card.choose({ on: want }) }
            Accessible.role: Accessible.CheckBox
            Accessible.name: qsTr("Keep older versions")
            Accessible.checked: checked
        }
    }

    // ---- how much room they take ------------------------------------------------------------
    Item {
        visible: card.known && card.st.cap > 0
        width: card.width
        height: room.height + 16
        Column {
            id: room
            x: 16
            width: parent.width - 32
            spacing: 7
            Rectangle {
                width: parent.width; height: 8
                radius: card.c.square ? 0 : 4
                color: card.c.mono ? card.c.bg : Paint.alpha(card.c.text, 0.1)
                border.width: card.c.mono ? 1 : 0
                border.color: card.c.text
                Rectangle {
                    width: card.st.used > 0 ? Math.max(height, Math.min(1, card.st.used / card.st.cap) * parent.width) : 0
                    height: parent.height
                    radius: parent.radius
                    color: card.c.mono ? card.c.text : card.c.accent
                    Behavior on width { NumberAnimation { duration: Theme.dur } }
                }
                Accessible.role: Accessible.ProgressBar
                Accessible.name: used.text
            }
            Words { id: used; text: qsTr("%1 of the %2 they may use").arg(Backup.bytes(card.st.used || 0)).arg(Backup.bytes(card.st.cap || 0)) }
            Words {
                visible: card.st.short === true
                text: qsTr("The disk is nearly full: until there’s room, only small files are kept, and the oldest versions go.")
            }
        }
    }

    Line {
        label: qsTr("Keep them for")
        Segmented {
            enabled: card.known && !Versions.asking
            options: [7, 30, 90].map((d) => ({ value: d, label: qsTr("%1 days").arg(d) }))
            current: card.st.days
            onPicked: (d) => { if (d !== card.st.days) card.choose({ days: d }) }
        }
    }
    Line {
        label: qsTr("Folders left alone")
        hint: qsTr("Cloud drives, USB sticks, virtual machines")
        PushButton { text: qsTr("Add a folder…"); enabled: card.known && !Versions.asking; onClicked: card.addFolder() }
    }
    Item {
        visible: card.alone.length > 0
        width: card.width
        height: own.height + 12
        Flow {
            id: own
            x: 16
            width: parent.width - 32
            spacing: 8
            Repeater {
                model: card.alone
                delegate: Rectangle {
                    id: one
                    required property string modelData
                    readonly property string name: modelData.startsWith(Versions.home + "/") ? modelData.slice(Versions.home.length + 1) : modelData
                    width: Math.min(own.width, oneName.implicitWidth + 44); height: 28
                    radius: card.c.square ? 0 : 7
                    color: card.c.mono ? card.c.bg : card.c.segBg
                    border.width: card.c.mono ? 1 : 0
                    border.color: card.c.text
                    Text {
                        id: oneName
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 40
                        elide: Text.ElideMiddle
                        text: one.name
                        color: card.c.text
                        font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    PathIcon {
                        anchors.right: parent.right; anchors.rightMargin: 9
                        anchors.verticalCenter: parent.verticalCenter
                        size: 13; lineWidth: 2.4
                        path: "M6 6l12 12 M18 6L6 18"
                        color: card.c.muted
                    }
                    MouseArea {
                        id: oneRemove
                        anchors.right: parent.right
                        width: 30; height: parent.height
                        enabled: !Versions.asking
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: card.choose({ left: card.alone.filter((p) => p !== one.modelData) })
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Keep versions of what’s in %1 again").arg(one.name)
                        Accessible.onPressAction: clicked(null)
                    }
                    HoverTip { target: oneRemove; hovered: oneRemove.containsMouse; text: qsTr("Remove") }
                }
            }
        }
    }
    Line {
        label: qsTr("Files changed lately: %1").arg(card.st.files || 0)
        PushButton { text: qsTr("Delete all older versions…"); enabled: card.known && !Versions.asking && card.st.versions > 0; onClicked: card.deleteAll() }
    }
    Item {
        visible: card.why !== "" || !card.known
        width: card.width
        height: problem.height + 14
        Words {
            id: problem
            x: 16
            width: parent.width - 32
            text: card.why !== "" ? card.why : qsTr("Zirah can’t tell how they are right now.")
            color: card.why !== "" ? card.c.bad : card.c.muted
        }
    }
}
