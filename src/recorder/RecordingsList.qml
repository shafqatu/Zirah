import QtQuick
import Zirah.Ui
import Zirah.Recorder
import "RecorderIcons.js" as Icons

// The recordings, as the board's left panel shows them: a search over names,
// tags and marker names, then Today, Yesterday, Last week…, each row with a
// small waveform, the name, the length and the preset (or its markers) and
// the size. The recording in progress comes first. At the bottom: how many,
// how much space, and where they are.
Item {
    id: list
    property string current: ""              // the open recording
    property bool recordView: true
    signal openRecording(string path)
    signal openLive()
    readonly property var c: Theme.c
    readonly property bool live: Recorder.busy

    // The search
    Rectangle {
        id: search
        x: 10; y: 12; width: parent.width - 20; height: 30
        radius: list.c.fieldRadius
        color: list.c.fieldBg
        border.width: input.activeFocus && !list.c.square ? 2 : 1
        border.color: input.activeFocus ? list.c.accent : list.c.fieldBorder
        PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: Icons.search; color: list.c.muted }
        TextInput {
            id: input
            objectName: "search"
            x: 30; width: parent.width - 40; height: parent.height
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: list.c.fieldText
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            text: Recordings.search
            onTextEdited: Recordings.search = text
            Keys.onEscapePressed: { text = ""; Recordings.search = ""; focus = false }
            Text {
                visible: input.text === ""
                width: parent.width; elide: Text.ElideRight   // (a hint that doesn't fit is cut short inside its box)
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Search names, notes, markers")
                color: list.c.muted
                font: input.font
            }
        }
    }
    function focusSearch() { input.forceActiveFocus() }

    LeftoversCard {
        id: leftovers
        x: 10; y: search.y + search.height + 10
        width: parent.width - 20
        visible: Recorder.leftovers.length > 0
    }

    ListView {
        id: view
        x: 0; y: (leftovers.visible ? leftovers.y + leftovers.height : search.y + search.height) + 6
        width: parent.width; height: footer.y - y - 6
        clip: true
        model: Recordings
        boundsBehavior: Flickable.StopAtBounds
        section.property: "group"
        // A day's heading; the recording in progress goes first under Today
        section.delegate: Column {
            required property string section
            width: view.width
            Heading { text: parent.section }
            LiveRow { visible: list.live && parent.section === qsTr("Today") }
        }
        // Nothing recorded today yet: Today and the recording in progress above the rest
        header: Column {
            width: view.width
            readonly property bool needed: list.live && Recordings.total >= 0 && (Recordings.count === 0 || Recordings.at(0).group !== qsTr("Today"))
            visible: needed
            height: needed ? implicitHeight : 0
            Heading { text: qsTr("Today") }
            LiveRow {}
        }
        delegate: Row_ {
            name: model.name
            detail: model.markerCount > 0 ? (model.markerCount === 1 ? qsTr("%1 · 1 marker").arg(RecorderApp.minutes(model.duration)) : qsTr("%1 · %2 markers").arg(RecorderApp.minutes(model.duration)).arg(model.markerCount))
                                          : RecorderApp.minutes(model.duration) + " · " + model.presetName
            sizeText: model.sizeText
            peaks: model.thumb
            on: !list.recordView && list.current === model.path
            onClicked: list.openRecording(model.path)
        }
        Text {
            visible: view.count === 0 && !list.live
            anchors.horizontalCenter: parent.horizontalCenter
            y: 30
            width: parent.width - 40
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: Recordings.search !== "" ? qsTr("Nothing matches “%1”.").arg(Recordings.search) : qsTr("Your recordings will be here, in Music › Recordings.")
            color: Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }
    ScrollBar { flickable: view; anchors.right: parent.right; anchors.top: view.top; anchors.bottom: view.bottom; width: 8 }

    Column {
        id: footer
        x: 20; width: parent.width - 40
        anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        spacing: 2
        Text {
            width: parent.width; elide: Text.ElideRight
            text: (Recordings.total === 1 ? qsTr("1 recording · %1").arg(Recordings.totalText) : qsTr("%1 recordings · %2").arg(Recordings.total).arg(Recordings.totalText))
            color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            width: parent.width; elide: Text.ElideRight
            text: qsTr("Music › Recordings, on this computer")
            color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    component Heading: Text {
        width: ListView.view ? ListView.view.width : 248
        height: 30
        leftPadding: 20; topPadding: 12
        text: ""
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
        font.capitalization: Font.AllUppercase
    }
    component LiveRow: Row_ {
        name: Recorder.currentName
        detail: Recorder.state === "paused" ? qsTr("Paused · %1").arg(RecorderApp.minutes(Recorder.elapsed)) : Recorder.state === "saving" ? qsTr("Saving…") : qsTr("Recording…")
        liveWave: true
        on: list.recordView
        height: visible ? 47 : 0
        onClicked: list.openLive()
    }

    // One row: a small waveform, the name and a line under it, the size
    component Row_: Item {
        id: row
        property string name: ""
        property string detail: ""
        property string sizeText: ""
        property var peaks: null
        property bool liveWave: false
        property bool on: false
        readonly property color ink: on || liveWave ? (Tokens.mono ? (on ? Tokens.monoBg : Tokens.monoInk) : Tokens.sideAccent) : Tokens.thumbInk
        signal clicked()
        width: ListView.view ? ListView.view.width : 248
        height: 47
        Rectangle {
            x: 10; width: parent.width - 20; height: 43; y: 2
            radius: Tokens.r
            color: row.on ? Tokens.rowOn : (mouse.containsMouse ? Theme.t.sideHover : "transparent")
        }
        Waveform {
            id: thumbWave
            x: 18; width: 64; height: 22
            anchors.verticalCenter: parent.verticalCenter
            live: row.liveWave
            span: 20
            barWidth: 1; barGap: 1
            gain: 1.3
            centerLine: true
            color: row.ink
            lineColor: row.ink
            playheadColor: "transparent"
            Binding { target: thumbWave; property: "peaks"; value: row.peaks; when: !row.liveWave && row.peaks !== null }
        }
        Column {
            x: 92; width: parent.width - 92 - (sizeLabel.visible ? sizeLabel.width + 26 : 18)
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text {
                width: parent.width; elide: Text.ElideRight
                text: row.name
                color: row.on ? Tokens.rowOnInk : Tokens.sideText
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: row.on ? Font.Bold : Font.DemiBold
            }
            Text {
                width: parent.width; elide: Text.ElideRight
                text: row.detail
                color: row.on && Tokens.mono ? Tokens.monoBg : Tokens.sideMuted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        Text {
            id: sizeLabel
            visible: row.sizeText !== ""
            anchors.right: parent.right; anchors.rightMargin: 18
            anchors.verticalCenter: parent.verticalCenter
            text: row.sizeText
            color: row.on && Tokens.mono ? Tokens.monoBg : Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: row.clicked() }
        Accessible.role: Accessible.ListItem
        Accessible.name: row.name + ", " + row.detail
    }
}
