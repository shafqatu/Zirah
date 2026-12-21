import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// "Save a report" (Updates & Recovery, and the card after a version went
// back by itself): what an update or a start-up problem looks like, for
// whoever helps: the version and the last starts (tries, going back), the
// updates, how the disk is locked and the security chip's state, and the
// errors of this start and the one before. No files, and names, networks and
// addresses are left out (zirah-settings-helper report, after an
// administrator's password: it reads the system's log). Saved as a text file
// where the person picks (Documents, Desktop, Downloads or a drive plugged
// in); nothing is sent. Same look as the recovery key's dialog.
Item {
    id: dlg
    property var host
    property bool open: false
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property var places: []
    property int chosen: 0
    readonly property bool saved: UpdatesInfo.reportSaved !== ""
    function show() {
        UpdatesInfo.clearReport()
        places = UpdatesInfo.reportPlaces()
        chosen = 0
        open = true
        Qt.callLater(() => card.forceActiveFocus())
    }
    function close() { if (UpdatesInfo.reportBusy) return; UpdatesInfo.clearReport(); open = false }
    function go() { if (!UpdatesInfo.reportBusy && places.length > 0) UpdatesInfo.saveReport(places[chosen].path) }

    parent: host ? host.picker.parent : null
    anchors.fill: parent
    z: 80
    visible: open
    Rectangle { anchors.fill: parent; color: dlg.t.ovBg }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }   // modal

    component Caps: Text {
        color: dlg.t.muted
        font.family: dlg.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.letterSpacing: 0.5
    }
    // What's in it: a small picture and the words
    component Part: Row {
        id: part
        property string glyph: ""
        property string text: ""
        width: parent ? parent.width : 0
        spacing: 10
        Rectangle {
            width: 26; height: 26
            radius: dlg.c.square ? 0 : 7
            color: dlg.c.mono ? dlg.c.bg : Paint.alpha("#3B82F6", 0.13)
            border.width: dlg.c.mono ? 1 : 0; border.color: dlg.c.text
            PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; path: part.glyph; color: dlg.c.mono ? dlg.c.text : "#3B82F6" }
        }
        Text {
            width: parent.width - 36; wrapMode: Text.Wrap
            anchors.verticalCenter: parent.verticalCenter
            text: part.text
            color: dlg.t.text
            font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(560, dlg.width - 40)
        height: col.implicitHeight + 44
        focus: true
        Keys.onEscapePressed: dlg.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        Column {
            id: col
            x: 24; y: 22
            width: parent.width - 48
            spacing: 14
            Row {
                width: parent.width
                spacing: 14
                Rectangle {
                    width: 44; height: 44
                    radius: dlg.c.square ? 0 : 22
                    color: dlg.c.mono ? dlg.c.bg : Paint.alpha(dlg.saved ? dlg.c.ok : "#3B82F6", 0.16)
                    border.width: dlg.c.mono ? 1 : 0; border.color: dlg.c.text
                    PathIcon {
                        anchors.centerIn: parent
                        size: 22; lineWidth: 2
                        path: dlg.saved ? "M5 12.5l4.5 4.5L19 7.5" : "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6"
                        color: dlg.c.mono ? dlg.c.text : dlg.saved ? dlg.c.ok : "#3B82F6"
                    }
                }
                Column {
                    width: parent.width - 58
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        id: title
                        width: parent.width; wrapMode: Text.Wrap
                        text: dlg.saved ? qsTr("The report is saved") : qsTr("Save a report")
                        color: dlg.t.text
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: dlg.saved ? UpdatesInfo.reportSaved
                                        : qsTr("For whoever helps you with an update or a start-up problem.")
                        color: dlg.t.muted
                        font.family: dlg.saved ? dlg.t.monoFont : dlg.t.font; font.pixelSize: Theme.fs(12)
                        elide: Text.ElideMiddle
                    }
                }
            }
            Column {
                visible: !dlg.saved
                width: parent.width
                spacing: 8
                Caps { text: qsTr("WHAT’S IN IT") }
                Part { glyph: "M4 12a8 8 0 1 0 2.3-5.6 M4 4v4h4 M12 8v4l3 2"; text: qsTr("This version, and how the last starts went: the tries, and going back") }
                Part { glyph: "M12 3v12 M7 10l5 5 5-5 M4 19h16"; text: qsTr("The updates: what’s on this computer and what’s waiting") }
                Part { glyph: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"; text: qsTr("How the disk is locked, and the security chip’s state") }
                Part { glyph: "M12 4l9 16H3z M12 10v4 M12 17h.01"; text: qsTr("The errors at this start and the one before") }
            }
            Text {
                visible: !dlg.saved
                width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1
                text: qsTr("No files, and no names: accounts, the computer’s name, networks and addresses are left out. Nothing is sent; you choose who gets it.")
                color: dlg.t.muted
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
            }
            // Where it goes
            Column {
                visible: !dlg.saved
                width: parent.width
                spacing: 8
                Caps { text: qsTr("SAVE IN") }
                Flow {
                    width: parent.width
                    spacing: 8
                    Repeater {
                        model: dlg.places
                        delegate: Rectangle {
                            id: place
                            required property var modelData
                            required property int index
                            readonly property bool on: dlg.chosen === index
                            width: placeRow.implicitWidth + 22; height: 32
                            radius: dlg.c.square ? 0 : 16
                            color: on ? (dlg.c.mono ? dlg.c.text : Paint.alpha(dlg.t.accent, 0.16)) : "transparent"
                            border.width: 1
                            border.color: on ? (dlg.c.mono ? dlg.c.text : dlg.t.accent) : dlg.t.fieldBorder
                            Row {
                                id: placeRow
                                anchors.centerIn: parent
                                spacing: 7
                                PathIcon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    size: 14; lineWidth: 2
                                    path: place.modelData.drive ? "M4 8h16v8H4z M8 12h.01 M16 12h2" : "M3 6h7l2 2h9v11H3z"
                                    color: place.on && dlg.c.mono ? dlg.c.bg : dlg.t.text
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: place.modelData.name
                                    color: place.on && dlg.c.mono ? dlg.c.bg : dlg.t.text
                                    font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5); font.weight: place.on ? Font.DemiBold : Font.Normal
                                }
                            }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.name
                            Accessible.checked: on
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: dlg.chosen = place.index }
                        }
                    }
                }
                Text {
                    visible: dlg.places.length === 0
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("There’s nowhere to save it: plug in a USB drive.")
                    color: dlg.c.warn
                    font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Text {
                visible: !dlg.saved
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("It reads the system’s log, so the administrator’s password is asked.")
                color: dlg.t.muted
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                visible: dlg.saved
                width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1
                text: qsTr("A text file: open it to see what’s in it before you pass it on.")
                color: dlg.t.text
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Text {
                visible: UpdatesInfo.reportError !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: UpdatesInfo.reportError
                color: dlg.c.bad
                font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                DialogButton { visible: !dlg.saved; text: qsTr("Cancel"); enabled: !UpdatesInfo.reportBusy; onClicked: dlg.close() }
                DialogButton {
                    visible: !dlg.saved
                    primary: true
                    enabled: !UpdatesInfo.reportBusy && dlg.places.length > 0
                    text: UpdatesInfo.reportBusy ? qsTr("Making it…") : qsTr("Save report")
                    onClicked: dlg.go()
                }
                DialogButton {
                    visible: dlg.saved
                    text: qsTr("Open it")
                    onClicked: Qt.openUrlExternally("file://" + UpdatesInfo.reportSaved)
                }
                DialogButton { visible: dlg.saved; primary: true; text: qsTr("Done"); onClicked: dlg.close() }
            }
        }
    }
}
