import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// While it checks
PageBody {
    id: page
    readonly property var p: Check.progress
    spacing: 15
    note: qsTr("It needs about 1 GB of memory until it’s done, then none.")

    RowLayout {
        Layout.fillWidth: true
        spacing: 16
        PageHead { Layout.fillWidth: true; title: qsTr("Checking %1").arg(Check.what.name || ""); text: qsTr("You can go on working. Closing this window doesn’t stop it.") }
        Column {
            visible: !!page.p.left
            Text { anchors.right: parent.right; text: page.p.left || ""; color: VirusLook.vInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold }
            Text { anchors.right: parent.right; text: qsTr("about"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        }
    }

    Belt { Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 190; middle: page.p.middle || ""; moving: page.visible && page.p.phase === "checking" }

    Column {
        Layout.fillWidth: true
        spacing: 8
        ProgressLine { width: parent.width; name: qsTr("Checking %1").arg(Check.what.name || ""); value: page.p.value ?? -1 }
        Item {
            width: parent.width; height: sizes.implicitHeight
            Text { id: sizes; text: page.p.sizes || ""; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
            Text { anchors.right: parent.right; text: page.p.files || ""; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: false
        spacing: 14
        PlainCard {
            Layout.fillWidth: true; Layout.preferredWidth: 150; Layout.fillHeight: true
            implicitHeight: Math.max(70, nowWords.implicitHeight + 28)
            readonly property var look: VirusLook.fileIcon(page.p.now || "")
            IconBox { id: nowBox; x: 18; anchors.verticalCenter: parent.verticalCenter; size: 40; path: parent.look.path; hue: parent.look.hue }
            TwoLines { id: nowWords; anchors { left: nowBox.right; leftMargin: 14; right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter } one: true; middle: true; title: page.p.now || "…"; text: page.p.nowText || " " }
        }
        Repeater {
            model: [{ n: page.p.known || "0", t: qsTr("on the list so far"), ink: page.p.anyKnown ? VirusLook.badInk : VirusLook.vInk }, { n: page.p.locked || "0", t: qsTr("locked with a password"), ink: VirusLook.warnInk }]
            delegate: PlainCard {
                id: count
                required property var modelData
                Layout.fillWidth: true; Layout.preferredWidth: 100; Layout.fillHeight: true
                implicitHeight: 70
                Text { id: number; x: 18; anchors.verticalCenter: parent.verticalCenter; text: count.modelData.n; color: count.modelData.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.Bold }
                Text { anchors { left: number.right; leftMargin: 13; right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter } text: count.modelData.t; wrapMode: Text.Wrap; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
            }
        }
    }
    buttons: [
        PushButton { height: 32; text: qsTr("Stop"); property string command: "stop"; onClicked: Check.stop() },
        PushButton { height: 32; primary: true; text: qsTr("Hide"); property string command: "hide"; onClicked: Check.hide() }
    ]
}
