import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// Last week on one page: what's worth a look, where the apps went and what was
// stopped at the wall, the camera and the microphone, the files, the computer.
PageBody {
    id: page
    readonly property var r: Report.report
    HeadCard {
        Layout.fillWidth: true; Layout.preferredHeight: 112
        move: "reads"
        above: page.r.when || ""
        title: page.r.headline || ""
        text: page.r.sub || ""
        PushButton { height: 30; text: Report.answers ? qsTr("Ask about it…") : qsTr("Network Monitor…"); onClicked: Report.ask() }
        PushButton { height: 30; icon: WeekLook.icons.back; text: qsTr("Earlier weeks"); onClicked: Report.go("weeks") }
    }
    Repeater {
        model: (page.r.strips || []).slice(0, 3)
        delegate: LookStrip {
            required property var modelData
            it: modelData
            Layout.fillWidth: true
            onFine: Report.fine(modelData.id, modelData.app || modelData.title, true)
            onLook: modelData.kind === "places" ? Report.look(modelData.id) : Weekly.open(modelData.open)
        }
    }
    // Lent this week (src/lend)
    LentCard {
        visible: rows.length > 0
        Layout.fillWidth: true; Layout.preferredHeight: implicitHeight
        rows: page.r.lent || []
    }
    PlainCard {
        visible: !!page.r.went
        Layout.fillWidth: true; Layout.fillHeight: true
        Layout.preferredHeight: Layout.minimumHeight
        Layout.minimumHeight: 46 + Math.max(page.r.went ? (page.r.went.places.length * ribbons.placeNeed + 8) : 0, page.r.went ? page.r.went.apps.length * 33 + 46 : 0, 120)
        Layout.maximumHeight: Layout.minimumHeight + 70
        Text { x: 14; y: 11; text: qsTr("Where your apps went"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
        Text { anchors { right: parent.right; rightMargin: 14 } y: 13; text: page.r.went ? page.r.went.total : ""; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        Ribbons { id: ribbons; anchors { fill: parent; leftMargin: 14; rightMargin: 14; topMargin: 36; bottomMargin: 10 } visible: went.apps !== undefined && went.apps.length > 0; went: page.r.went || ({}); stopped: page.r.stopped || null }
        Text { anchors.centerIn: parent; visible: !!page.r.went && page.r.went.apps.length === 0; text: qsTr("No app went online this week."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
    }
    // With "Where your apps went" off, what was stopped still has its line
    PlainCard {
        visible: !page.r.went && !!page.r.stopped
        Layout.fillWidth: true; Layout.preferredHeight: 64
        IconBox { id: shield; x: 14; anchors.verticalCenter: parent.verticalCenter; size: 36; path: WeekLook.icons.shield; hue: WeekLook.green }
        TwoLines { anchors { left: shield.right; leftMargin: 12; right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter } title: page.r.stopped ? page.r.stopped.title : ""; text: page.r.stopped ? page.r.stopped.text : "" }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.maximumHeight: implicitHeight
        spacing: 10
        UsedCard { visible: !!page.r.used; Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 354; used: page.r.used || ({}); days: page.r.days || [] }
        FilesCard { visible: !!page.r.files; Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 316; files: page.r.files || ({}); days: page.r.days || [] }
        ComputerCard { visible: rows.length > 0; Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 316; rows: page.r.computer || [] }
    }
    Item { visible: !page.r.went; Layout.fillHeight: true; Layout.fillWidth: true }
}
