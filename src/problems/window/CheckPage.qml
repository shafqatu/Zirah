pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Zirah.Ui
import Zirah.App

// Zirah Doctor's "Will Zirah work on this computer?", run from the install stick, as a
// report (CONTRACT.md, "A check of a computer"): the whole text to read before it goes,
// cleaned on this computer, and a second tick, off at the start, for one row on the public
// list at zirah.org. Under the tick, the row itself, exactly as it would appear there.
// Nothing goes without Send, and never by itself.
PageBody {
    id: page
    readonly property var c: Problems.check
    readonly property bool listed: page.c.list === true
    readonly property string name: page.c.name || ""
    readonly property var labels: ({ home: qsTr("your home folder"), you: qsTr("your user name"), computer: qsTr("this computer’s name"),
                                     wifi: qsTr("your Wi-Fi’s name"), drive: qsTr("drive names"), file: qsTr("names of files"),
                                     address: qsTr("internet addresses"), taken: qsTr("taken out by you") })
    readonly property var partNames: ({ wifi: qsTr("Wi-Fi"), bluetooth: qsTr("Bluetooth"), speakers: qsTr("Speakers"), mic: qsTr("Microphone"),
                                        camera: qsTr("Camera"), graphics: qsTr("Graphics"), touchpad: qsTr("Touchpad"), keys: qsTr("Keyboard keys"),
                                        sleep: qsTr("Sleep and wake"), battery: qsTr("Battery"), fingerprint: qsTr("Fingerprint reader"), disk: qsTr("Disk"),
                                        secureboot: qsTr("Secure Boot"), printers: qsTr("Printers") })
    readonly property var verdictNames: ({ works: qsTr("works"), step: qsTr("works after a step"), notyet: qsTr("doesn’t work yet"),
                                           nothere: qsTr("this computer has none"), untried: qsTr("not tried") })
    // One small dot per part: green works, amber after a step, red not yet, grey not here, a ring not tried
    function dotColor(v) {
        return v === "works" ? Look.okInk : v === "step" ? Look.warnInk : v === "notyet" ? Look.noInk : v === "nothere" ? Look.slate : "transparent"
    }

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
        title: page.name !== "" ? qsTr("Your check of %1", "a computer's maker and model").arg(page.name) : qsTr("Your check of this computer")
        sub: qsTr("Read it first: this is exactly what will be sent, already cleaned on this computer.")
        more: qsTr("Zirah %1 · %2").arg(page.c.zirah || "").arg(page.c.arch || "")
        move: "reads"
        moveText: qsTr("The professor reads the report.")
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 400
        spacing: 12

        ColumnLayout {
            Layout.preferredWidth: 410
            Layout.maximumWidth: 410
            Layout.fillHeight: true
            spacing: 10

            // The second tick, and the row it would put on the list
            PlainCard {
                Layout.fillWidth: true
                implicitHeight: listCol.implicitHeight + 28
                Column {
                    id: listCol
                    x: 14; y: 14; width: parent.width - 28
                    spacing: 10

                    Item {
                        id: tick
                        width: parent.width
                        implicitHeight: Math.max(18, tickWords.implicitHeight)
                        height: implicitHeight
                        activeFocusOnTab: true
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: tickWords.text
                        Accessible.checked: page.listed
                        Keys.onSpacePressed: Problems.setList(!page.listed)
                        Rectangle {
                            id: box
                            y: 1
                            width: 18; height: 18
                            radius: Look.square ? 0 : 4
                            color: page.listed && !Look.mono ? Look.accent : "transparent"
                            border.width: page.listed && !Look.mono ? 0 : 1.5
                            border.color: Look.mono ? Look.ink : Theme.c.muted
                            PathIcon {
                                anchors.centerIn: parent
                                visible: page.listed
                                size: 13; lineWidth: 3
                                path: Look.icons.check
                                color: Look.mono ? Look.ink : "#FFFFFF"
                            }
                            Rectangle {
                                visible: tick.activeFocus
                                anchors.fill: parent; anchors.margins: -3
                                radius: parent.radius + 3
                                color: "transparent"; border.width: 2; border.color: Look.accent
                            }
                        }
                        Text {
                            id: tickWords
                            anchors.left: box.right; anchors.leftMargin: 10; anchors.right: parent.right
                            wrapMode: Text.Wrap
                            text: qsTr("Also add this computer to the public list on zirah.org")
                            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                        }
                        TapHandler { onTapped: { tick.forceActiveFocus(); Problems.setList(!page.listed) } }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                    }
                    Text {
                        width: parent.width
                        leftPadding: 28
                        wrapMode: Text.Wrap
                        text: qsTr("Only the row below appears: the maker and model, the chips, the Zirah version, the month, and what worked. Never your name, files, networks, where you are or the computer’s serial number. We look at each row before it goes up, and it stays until you remove it with this report’s number.")
                        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }

                    // The row, as zirah.org/computers.html would show it
                    Rectangle {
                        id: row
                        width: parent.width
                        height: rowCol.implicitHeight + 20
                        radius: Look.boxR
                        color: Look.mono ? Look.paper : Look.accentSoft
                        border.width: 1
                        border.color: page.listed ? Look.accent : Look.line
                        opacity: page.listed ? 1 : 0.6
                        Behavior on opacity { NumberAnimation { duration: Theme.dur } }
                        Accessible.role: Accessible.StaticText
                        Accessible.name: qsTr("The row on the list: %1").arg([page.name, page.c.chips, page.c.zirah, page.c.month].filter((x) => !!x).join(", "))
                        Column {
                            id: rowCol
                            x: 12; y: 10; width: parent.width - 24
                            spacing: 6
                            Text {
                                width: parent.width
                                text: page.listed ? qsTr("The row, as it will appear") : qsTr("The row it would add")
                                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                                font.capitalization: Font.AllUppercase; font.letterSpacing: 0.4
                            }
                            Item {
                                width: parent.width
                                height: Math.max(nameText.implicitHeight, whenText.implicitHeight)
                                Text {
                                    id: nameText
                                    anchors.left: parent.left; anchors.right: whenText.left; anchors.rightMargin: 10
                                    elide: Text.ElideRight
                                    text: page.name !== "" ? page.name : qsTr("A computer without a name")
                                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                                }
                                Text {
                                    id: whenText
                                    anchors.right: parent.right; anchors.baseline: nameText.baseline
                                    text: qsTr("Zirah %1 · %2").arg(page.c.zirah || "").arg(page.c.month || "")
                                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                                }
                            }
                            Text {
                                width: parent.width
                                visible: text !== ""
                                wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                                text: page.c.chips || ""
                                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                            }
                            Flow {
                                width: parent.width
                                spacing: 5
                                Repeater {
                                    model: page.c.parts || []
                                    delegate: Rectangle {
                                        id: dot
                                        required property var modelData
                                        width: 14; height: 14; radius: 7
                                        color: page.dotColor(dot.modelData.verdict)
                                        border.width: dot.modelData.verdict === "untried" || Look.mono ? 1.5 : 0
                                        border.color: Look.mono ? Look.ink : Look.ringOff
                                        Accessible.role: Accessible.StaticText
                                        Accessible.name: (page.partNames[dot.modelData.key] || dot.modelData.key) + ": " + (page.verdictNames[dot.modelData.verdict] || "")
                                        HoverHandler { id: dotHover }
                                        HoverTip { target: dot; hovered: dotHover.hovered; text: dot.Accessible.name }
                                    }
                                }
                            }
                        }
                    }
                    // What the dots mean
                    Flow {
                        width: parent.width
                        spacing: 12
                        Repeater {
                            model: ["works", "step", "notyet", "nothere", "untried"]
                            delegate: Row {
                                id: key
                                required property string modelData
                                spacing: 5
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 10; height: 10; radius: 5
                                    color: page.dotColor(key.modelData)
                                    border.width: key.modelData === "untried" || Look.mono ? 1.5 : 0
                                    border.color: Look.mono ? Look.ink : Look.ringOff
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: page.verdictNames[key.modelData]
                                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                            }
                        }
                    }
                }
            }

            // Taken out on this computer
            PlainCard {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: takenCol.implicitHeight + 24
                Column {
                    id: takenCol
                    x: 14; y: 12; width: parent.width - 28
                    spacing: 8
                    Text { text: qsTr("Taken out on this computer"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: Problems.tags.length === 0 ? qsTr("Nothing personal was found in it.")
                            : Problems.tags.map((x) => (page.labels[x.tag] || x.tag) + " × " + x.count).join(" · ")
                        color: Problems.tags.length === 0 ? Theme.c.muted : Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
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
                Text { anchors.right: parent.right; text: qsTr("%1 · no pictures, no files").arg(Problems.size); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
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
