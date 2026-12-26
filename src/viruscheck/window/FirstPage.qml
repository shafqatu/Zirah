import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// The first time: what it fetches, what it's good for and what it can't do.
// Once asked for, the two downloads show here, and the check starts by itself.
PageBody {
    id: page
    readonly property var f: Check.first
    readonly property bool getting: f.getting === true
    note: f.problem ? f.problem : getting ? qsTr("The check starts by itself when both are here.") : qsTr("You can take it off again in Security Center.")
    noteBad: !!f.problem
    Words {
        Layout.fillWidth: true
        Layout.preferredHeight: page.getting ? 158 : 190
        move: page.getting ? "waiting" : "books"
        loop: page.getting
        title: page.getting ? qsTr("Fetching it now") : page.f.onlyList ? qsTr("The list of known viruses isn’t here yet") : qsTr("I need the list of known viruses first")
        titleSize: 25
        text: page.getting ? qsTr("You can go on working. It takes about a minute on a fast connection.")
                           : qsTr("Zirah doesn’t come with one, because most people never need it. The checker and its list are ClamAV, which is open source.")
    }
    // What it costs
    RowLayout {
        visible: !page.getting
        Layout.fillWidth: true
        spacing: 14
        Repeater {
            model: [{ n: page.f.size || "", t: qsTr("to download, once. After that only what’s new.") }, { n: qsTr("1 GB"), t: qsTr("of memory, only while it checks.") },
                    { n: qsTr("0 files"), t: qsTr("of yours leave this computer.") }]
            delegate: PlainCard {
                id: fact
                required property var modelData
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: 100
                implicitHeight: factWords.implicitHeight + 32
                Column {
                    id: factWords
                    x: 20; y: 16; width: parent.width - 40
                    spacing: 4
                    Text { width: parent.width; text: fact.modelData.n; elide: Text.ElideRight; color: VirusLook.vInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(30); font.weight: Font.Bold }
                    Text { width: parent.width; text: fact.modelData.t; wrapMode: Text.Wrap; lineHeight: 1.15; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
                }
            }
        }
    }
    // Its two downloads
    PlainCard {
        visible: page.getting
        Layout.fillWidth: true
        implicitHeight: steps.implicitHeight + 40
        Column {
            id: steps
            x: 20; y: 20; width: parent.width - 40
            spacing: 22
            Repeater {
                model: page.f.steps || []
                delegate: Column {
                    id: step
                    required property var modelData
                    width: steps.width
                    spacing: 8
                    Item {
                        width: parent.width; height: name.implicitHeight
                        Text { id: name; text: step.modelData.title; color: step.modelData.state === "next" ? Theme.c.muted : Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        Text { anchors.right: parent.right; anchors.baseline: name.baseline; text: step.modelData.text; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                    }
                    ProgressLine { width: parent.width; name: step.modelData.title; value: step.modelData.value }
                }
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 14
        Repeater {
            model: [{ title: qsTr("What it’s good for"), d: VirusLook.icons.check, ok: true, rows: [qsTr("A program from a website, before you open it"), qsTr("A stick or a folder someone gave you"), qsTr("A file you’re sending to someone with Windows")] },
                    { title: qsTr("What it can’t do"), d: VirusLook.icons.cross, ok: false, rows: [qsTr("Know a virus that’s too new for the list"), qsTr("Stop you typing a password into a false page"), qsTr("Keep watch: it only looks when you ask")] }]
            delegate: PlainCard {
                id: side
                required property var modelData
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: 100
                implicitHeight: sideWords.implicitHeight + 32
                Column {
                    id: sideWords
                    x: 20; y: 16; width: parent.width - 40
                    spacing: 12
                    Text { width: parent.width; text: side.modelData.title; wrapMode: Text.Wrap; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
                    Repeater {
                        model: side.modelData.rows
                        delegate: Item {
                            id: line
                            required property string modelData
                            width: sideWords.width; height: lineWords.implicitHeight
                            PathIcon { y: Math.max(0, (Theme.fs(13.5) * 1.3 - 17) / 2); size: 17; lineWidth: 2.6; path: side.modelData.d; color: side.modelData.ok ? VirusLook.okInk : VirusLook.warnInk }
                            Text { id: lineWords; x: 29; width: parent.width - 29; text: line.modelData; wrapMode: Text.Wrap; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5) }
                        }
                    }
                }
            }
        }
    }
    buttons: [
        PushButton {
            id: notNowButton
            height: 32; text: page.getting ? qsTr("Stop") : qsTr("Not now"); onClicked: page.getting ? Check.stopGetting() : Check.close()
            HoverHandler { id: notNowButtonHover }
            HoverTip { target: notNowButton; hovered: notNowButtonHover.hovered && !page.getting; text: qsTr("Not now") + " (Esc)" }
        },
        PushButton { height: 32; visible: !page.getting; primary: true; enabled: page.f.can !== false; property string command: "get"; text: page.f.problem ? qsTr("Try again") : Check.what.name ? qsTr("Get it and check") : qsTr("Get it"); onClicked: Check.get() }
    ]
}
