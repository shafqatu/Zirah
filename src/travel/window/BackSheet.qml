import QtQuick
import Zirah.Ui

// The trip's name and the day back: a reminder, not a lock.
FocusScope {
    id: sheet
    property var plan: null
    property date month: new Date()
    visible: false
    z: 60
    function open() { month = new Date(plan.back.getFullYear(), plan.back.getMonth(), 1, 12); title.text = plan.name; visible = true; title.input.forceActiveFocus() }
    function close() { visible = false }
    readonly property int first: Qt.locale().firstDayOfWeek % 7
    readonly property var days: {
        const out = [], d = new Date(month.getFullYear(), month.getMonth(), 1, 12)
        const lead = (d.getDay() - first + 7) % 7, n = new Date(month.getFullYear(), month.getMonth() + 1, 0).getDate()
        for (let i = 0; i < lead; ++i) out.push(null)
        for (let i = 1; i <= n; ++i) out.push(new Date(month.getFullYear(), month.getMonth(), i, 12))
        return out
    }
    readonly property date today: { const d = new Date(); d.setHours(0, 0, 0, 0); return d }
    Keys.onEscapePressed: close()
    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25); radius: Theme.t.panelRadius }
    MouseArea { anchors.fill: parent; onClicked: sheet.close() }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: 364; height: col.implicitHeight + 40
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Your trip")
        MouseArea { anchors.fill: parent }
        Column {
            id: col
            x: 20; y: 20; width: parent.width - 40
            spacing: 12
            Line { text: qsTr("Your trip"); size: 15; strong: true; color: Theme.t.text }
            Field { id: title; width: parent.width; height: 34; name: qsTr("The trip’s name"); placeholder: qsTr("The trip’s name") }
            Item {
                width: parent.width; height: 28
                Line { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Back on %1").arg(Travel.dayText(sheet.plan.back)); strong: true; color: Theme.t.text }
                Row {
                    anchors.right: parent.right
                    Repeater {
                        model: [-1, 1]
                        Rectangle {
                            id: monthButton
                            required property int modelData
                            width: 28; height: 28; radius: VirusLook.square ? 0 : 14
                            color: turn.containsMouse ? Theme.t.hover : "transparent"
                            PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2.4; path: parent.modelData < 0 ? TravelLook.icons.left : TravelLook.icons.right; color: Theme.t.text }
                            Accessible.role: Accessible.Button
                            Accessible.name: modelData < 0 ? qsTr("The month before") : qsTr("The next month")
                            MouseArea { id: turn; anchors.fill: parent; hoverEnabled: true; onClicked: sheet.month = new Date(sheet.month.getFullYear(), sheet.month.getMonth() + parent.modelData, 1, 12) }
                            HoverTip { target: monthButton; hovered: turn.containsMouse; text: monthButton.Accessible.name }
                        }
                    }
                }
            }
            Line { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: Qt.locale().standaloneMonthName(sheet.month.getMonth()) + " " + Say.digits(String(sheet.month.getFullYear())); size: 12.5; color: Theme.t.muted }
            Grid {
                columns: 7
                Repeater {
                    model: 7
                    Line { required property int index; width: (col.width) / 7; height: 24; horizontalAlignment: Text.AlignHCenter; text: Qt.locale().standaloneDayName((sheet.first + index) % 7, Locale.NarrowFormat); size: 11.5; color: Theme.t.muted }
                }
                Repeater {
                    model: sheet.days
                    Item {
                        id: cell
                        required property var modelData
                        readonly property bool can: modelData !== null && modelData >= sheet.today
                        readonly property bool on: modelData !== null && modelData.toDateString() === sheet.plan.back.toDateString()
                        width: col.width / 7; height: 34
                        Rectangle { visible: cell.on || (pick.containsMouse && cell.can); anchors.centerIn: parent; width: 30; height: 30; radius: VirusLook.square ? 0 : 15; color: cell.on ? VirusLook.accent : Theme.t.hover }
                        Line { anchors.centerIn: parent; text: cell.modelData ? Say.digits(String(cell.modelData.getDate())) : ""; color: cell.on ? (VirusLook.mono ? VirusLook.paper : "#FFFFFF") : Theme.t.text; opacity: cell.can ? 1 : 0.4 }
                        MouseArea { id: pick; anchors.fill: parent; enabled: cell.can; hoverEnabled: true; onClicked: sheet.plan.back = cell.modelData }
                    }
                }
            }
            Line { width: parent.width; text: qsTr("Only a reminder. It doesn’t lock or open anything."); size: 12; color: Theme.t.muted }
            PushButton { anchors.right: parent.right; height: 32; primary: true; text: qsTr("Done"); onClicked: { if (title.text.trim() !== "") sheet.plan.name = title.text.trim(); sheet.close() } }
        }
    }
}
