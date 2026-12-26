import QtQuick
import QtQuick.Layouts
import Zirah.Ui
import Zirah.App

// What's sent (the board "What's sent"): the whole report, cleaned on this
// computer, to read before it goes. A crash's report has a place for your own
// words; a problem's was written on the page before. Each part can be
// switched off, and anything selected can be taken out.
PageBody {
    id: page
    readonly property bool crash: Problems.kind === "crash"
    readonly property bool oom: Problems.subject === "oom"          // Linux stopped it for using all the memory
    readonly property bool logLine: Problems.subject === "log"      // a line of the log the person picked
    readonly property string name: Problems.app.name || ""
    readonly property var labels: ({ home: qsTr("your home folder"), you: qsTr("your user name"), computer: qsTr("this computer’s name"),
                                     wifi: qsTr("your Wi-Fi’s name"), drive: qsTr("drive names"), file: qsTr("names of files"),
                                     address: qsTr("internet addresses"), taken: qsTr("taken out by you") })
    note: Problems.result.error ? Problems.result.error
        : qsTr("It goes only to %1, where %2 reads it, and is deleted after 90 days. You can ask to delete it sooner in Control Panel › Privacy.")
              .arg(Problems.host).arg(Problems.blanks.keeper || "[NAME]")
    buttons: [
        PushButton { text: qsTr("Cancel"); onClicked: Problems.back() },
        PushButton {
            id: sendButton
            text: Problems.busy ? qsTr("Sending…") : qsTr("Send report"); primary: true; enabled: !Problems.busy; onClicked: Problems.send()
            HoverHandler { id: sendHover }
            HoverTip { target: sendButton; hovered: sendHover.hovered && !Problems.busy; text: qsTr("Send report") + " (Ctrl+Return)" }
        }
    ]

    Hero {
        Layout.fillWidth: true
        appId: Problems.app.id || ""
        title: page.crash ? qsTr("%1 stopped at %2").arg(page.name).arg(Problems.app.when) : qsTr("Your report about %1").arg(page.name)
        sub: qsTr("Read it first: this is exactly what will be sent, already cleaned on this computer.")
        move: "reads"
        moveText: qsTr("The professor reads the report.")
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 380
        spacing: 12

        ColumnLayout {
            Layout.preferredWidth: 410
            Layout.maximumWidth: 410
            Layout.fillHeight: true
            spacing: 10

            // Your own words (a crash's and a log line's; a problem's are in the report already)
            PlainCard {
                visible: page.crash || page.logLine
                Layout.fillWidth: true
                implicitHeight: wordsCol.implicitHeight + 28
                Column {
                    id: wordsCol
                    x: 14; y: 14; width: parent.width - 28
                    spacing: 8
                    TwoLines { width: parent.width; title: qsTr("In your own words"); text: qsTr("If you like: what were you doing?") }
                    WordsBox {
                        width: parent.width; height: 64
                        name: qsTr("In your own words")
                        text: Problems.words
                        onEdited: (t) => Problems.words = t
                    }
                }
            }

            // What goes with it
            PlainCard {
                Layout.fillWidth: true
                implicitHeight: goesCol.implicitHeight + 24
                Column {
                    id: goesCol
                    x: 14; y: 12; width: parent.width - 28
                    spacing: 2
                    Text { text: qsTr("What goes with it"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; bottomPadding: 4 }
                    PartRow {
                        visible: page.crash && !page.oom
                        icon: Look.more.steps; hue: Look.red
                        title: qsTr("Where it failed"); text: qsTr("The last steps inside %1, by name").arg(page.name)
                        checked: Problems.parts.frames
                        onToggled: (on) => Problems.setPart("frames", on)
                    }
                    // (no stack when Linux stops a program for its memory: its figures instead)
                    PartRow {
                        visible: page.oom
                        icon: Look.more.steps; hue: Look.red
                        title: qsTr("How much memory it used"); text: qsTr("As Linux wrote it down when it stopped %1").arg(page.name)
                        checked: Problems.parts.frames
                        onToggled: (on) => Problems.setPart("frames", on)
                    }
                    PartRow {
                        visible: Problems.logCount > 0
                        icon: Look.more.log; hue: "#7C3AED"
                        title: page.logLine ? qsTr("What %1 wrote around it").arg(page.name)
                             : page.crash ? qsTr("What %1 wrote just before").arg(page.name) : qsTr("What %1 wrote in the last 10 minutes").arg(page.name)
                        text: page.logLine ? qsTr("From the same program, cleaned")
                            : page.crash ? qsTr("The last %n line(s), cleaned", "", Problems.logCount) : qsTr("Cleaned, like every report")
                        checked: Problems.parts.log
                        onToggled: (on) => Problems.setPart("log", on)
                    }
                    PartRow {
                        icon: Look.more.computer; hue: Look.teal
                        title: qsTr("This computer"); text: Problems.factsLine
                        checked: Problems.parts.facts
                        onToggled: (on) => Problems.setPart("facts", on)
                    }
                }
            }

            // Taken out on this computer
            PlainCard {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Column {
                    x: 14; y: 12; width: parent.width - 28
                    spacing: 8
                    Text { text: qsTr("Taken out on this computer"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text {
                        visible: Problems.tags.length === 0
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Nothing personal was found in it.")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Grid {
                        width: parent.width
                        columns: 2
                        columnSpacing: 10; rowSpacing: 6
                        Repeater {
                            model: Problems.tags
                            delegate: Row {
                                required property var modelData
                                width: (parent.width - 10) / 2
                                spacing: 6
                                Rectangle {
                                    width: markText.implicitWidth + 8; height: markText.implicitHeight + 4
                                    radius: Look.square ? 0 : 4
                                    color: Look.mono ? Look.paper : Look.dk ? "#5B4A1F" : "#FDE7B0"
                                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                    LayoutMirroring.enabled: false
                                    Text { id: markText; anchors.centerIn: parent; text: modelData.mark; color: Look.mono ? Look.ink : Look.dk ? "#FDE68A" : "#7C4A03"; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - x - countText.width - 6
                                    elide: Text.ElideRight
                                    text: page.labels[modelData.tag] || ""
                                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                                }
                                Text { id: countText; anchors.verticalCenter: parent.verticalCenter; text: "× " + modelData.count; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                            }
                        }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: paperView.picked !== "" ? qsTr("Selected: “%1”").arg(paperView.picked.length > 60 ? paperView.picked.slice(0, 59) + "…" : paperView.picked)
                                                     : qsTr("Select anything else in the report to take it out too.")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Row {
                        spacing: 8
                        PushButton {
                            visible: paperView.picked.trim() !== ""
                            text: qsTr("Take it out")
                            onClicked: { Problems.takeOut(paperView.picked); paperView.unselect() }
                        }
                        LinkText {
                            visible: Problems.tags.some((x) => x.tag === "taken")
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Put back what I took out")
                            onClicked: Problems.putBack()
                        }
                    }
                }
            }
        }

        // Exactly what is sent
        PlainCard {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Item {
                id: paperHead
                x: 14; y: 12; width: parent.width - 28; height: 22
                Text { text: qsTr("Exactly what is sent"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text { anchors.right: parent.right; text: qsTr("%1 · no pictures, no memory").arg(Problems.size); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
            Paper {
                id: paperView
                x: 14; y: paperHead.y + paperHead.height + 8
                width: parent.width - 28; height: parent.height - y - 14
                text: Problems.paper
            }
        }
    }
}
