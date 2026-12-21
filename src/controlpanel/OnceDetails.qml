import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint
import "NetFormat.js" as F

// One row of Just this once's list, opened: when it ran, each site it tried
// (stopped or allowed), what it wrote and started inside its locker, and what
// was kept out of it.
Rectangle {
    id: box
    property var owner                  // OncePage, for its colours
    property var entry: ({})
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var sites: entry.sites || []
    readonly property var programs: entry.programs || []
    readonly property var kept: entry.kept || []
    implicitHeight: lines.implicitHeight + 22
    radius: c.square ? 0 : 8
    color: c.mono ? c.bg : Paint.alpha(c.text, 0.035)
    border.width: 1; border.color: c.mono ? c.text : Paint.alpha(c.text, 0.08)

    component Words: Text {
        textFormat: Text.PlainText      // names of files and sites, which anyone may have made up
        color: box.c.text
        font.family: box.t.font; font.pixelSize: Theme.fs(12)
        wrapMode: Text.Wrap
    }
    // What about it, in a word, and beside it what happened
    component Fact: Item {
        id: fact
        property string icon
        property string label
        property string text: ""
        property string mood: "none"
        default property alias more: factMore.data
        readonly property var ink: box.owner.tone[mood]
        width: parent ? parent.width : 0
        height: Math.max(26, factTexts.implicitHeight)
        Rectangle {
            id: factIcon
            width: 26; height: 26; radius: box.c.square ? 0 : 7
            color: fact.ink.soft
            border.width: box.c.mono ? 1 : 0; border.color: box.c.text
            PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2; path: fact.icon; color: fact.ink.ink }
        }
        Words { id: factLabel; x: 36; y: 5; width: 84; text: fact.label; font.weight: Font.DemiBold }
        Column {
            id: factTexts
            x: 36 + 84 + 10; width: parent.width - x
            topPadding: 5
            spacing: 6
            Words { visible: text !== ""; width: parent.width; text: fact.text; color: box.c.mono ? box.c.text : box.c.muted }
            Column { id: factMore; width: parent.width; spacing: 6 }
        }
    }

    Column {
        id: lines
        x: 12; y: 11
        width: parent.width - 24
        spacing: 8
        Fact {
            icon: AiPaint.icons.clock; label: qsTr("Opened")
            text: Once.when(box.entry.started) + (box.entry.app ? " · " + box.entry.app : "")
        }
        Fact {
            visible: box.entry.password === true
            icon: AiPaint.icons.key; label: qsTr("Password"); mood: "warn"
            text: qsTr("A page in it asked for one. Zirah Passwords doesn’t fill in here.")
        }
        Fact {
            icon: AiPaint.icons.globe; label: qsTr("The internet")
            mood: box.entry.stopped > 0 ? "warn" : "none"
            text: box.entry.online ? (box.sites.length === 0 ? qsTr("On for this once. It went nowhere.") : qsTr("On for this once."))
                                   : (box.sites.length === 0 ? qsTr("Off. It tried nothing.") : box.sites.length === 1 ? qsTr("Off. It tried 1 site:") : qsTr("Off. It tried %n sites:", "", box.sites.length))
            Flow {
                visible: box.sites.length > 0
                width: parent.width
                spacing: 6
                Repeater {
                    model: box.sites
                    delegate: Rectangle {
                        id: site
                        required property var modelData
                        readonly property var ink: box.owner.tone[modelData.allowed ? "ok" : "warn"]
                        width: Math.min(parent.width, siteRow.implicitWidth + 18); height: Math.max(22, siteRow.implicitHeight + 6)
                        radius: box.c.square ? 0 : 11
                        color: ink.soft
                        border.width: box.c.mono ? 1 : 0; border.color: box.c.text
                        Accessible.role: Accessible.StaticText
                        Accessible.name: modelData.name + ", " + siteWord.text
                        Row {
                            id: siteRow
                            x: 9; anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            Words { width: Math.min(implicitWidth, site.parent ? site.parent.width - siteWord.implicitWidth - 24 : implicitWidth); wrapMode: Text.NoWrap; elide: Text.ElideMiddle; text: site.modelData.name; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium }
                            Words {
                                id: siteWord
                                wrapMode: Text.NoWrap
                                text: (site.modelData.allowed ? qsTr("allowed") : qsTr("stopped")) + (site.modelData.times > 1 ? " · " + qsTr("%n times", "", site.modelData.times) : "")
                                color: site.ink.ink; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                            }
                        }
                    }
                }
            }
        }
        Fact {
            visible: box.entry.files > 0
            icon: AiPaint.icons.doc; label: qsTr("Written")
            text: (box.entry.files === 1 ? qsTr("1 file") : qsTr("%n files", "", box.entry.files)) + (box.entry.size ? ", " + box.entry.size : "") + ". " + qsTr("Gone with its locker.")
        }
        Fact {
            visible: box.programs.length > 0
            icon: F.icons.apps; label: qsTr("Started")
            text: box.programs.join(", ")
        }
        Fact {
            icon: box.kept.length > 0 ? AiPaint.icons.down : AiPaint.icons.trash
            label: box.kept.length > 0 ? qsTr("Kept") : qsTr("Left behind")
            mood: "ok"
            text: box.kept.length > 0 ? box.kept.join(", ") + " · " + qsTr("in Downloads") : qsTr("Nothing")
        }
    }
}
