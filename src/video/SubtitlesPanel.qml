import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// Subtitles: the tracks in the film and in files beside it (or one you add),
// how plain subtitles look, their size and place, their timing, and a second
// language on top. Styled subtitles (ASS) keep their own fonts and effects.
SidePanel {
    id: panel
    required property var player
    signal addFile()
    title: qsTr("Subtitles")
    note: qsTr("V cycles · J off")

    readonly property var tracks: player.subtitleTracks
    function external() {
        for (let i = 0; i < tracks.length; ++i) if (tracks[i].external) return tracks[i]
        return null
    }

    Column {
        width: parent.width
        spacing: 2
        Repeater {
            model: panel.tracks
            delegate: RadioRow {
                required property var modelData
                label: modelData.title
                detail: modelData.detail
                checked: panel.player.sid === modelData.id
                onClicked: panel.player.setSubtitleTrack(modelData.id)
            }
        }
        RadioRow { label: qsTr("Off"); checked: panel.player.sid === 0; onClicked: panel.player.setSubtitleTrack(0) }
    }
    Row {
        spacing: 6
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.4; path: Icons.plus; color: Tokens.sideAccent }
        Text {
            text: qsTr("Add a subtitle file…")
            color: Tokens.sideAccent
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            Accessible.role: Accessible.Button; Accessible.name: qsTr("Add a subtitle file…")
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.addFile() }
        }
    }
    Text {
        width: parent.width
        visible: panel.external() !== null
        wrapMode: Text.WordWrap
        text: visible ? qsTr("Found beside the video and added: %1").arg(panel.external().title) : ""
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
    }

    PanelTitle { text: qsTr("Look") }
    Row {
        width: parent.width
        spacing: 6
        Repeater {
            model: [{ id: "plain", name: qsTr("Plain") }, { id: "yellow", name: qsTr("Yellow") }, { id: "box", name: qsTr("Box behind") }, { id: "outline", name: qsTr("Outline", "subtitle look: a dark edge around the letters") }]
            delegate: Column {
                id: lookItem
                required property var modelData
                readonly property bool on: panel.player.subLook === modelData.id
                width: (parent.width - 18) / 4
                spacing: 4
                Rectangle {
                    width: parent.width; height: 38
                    radius: Tokens.smallR
                    gradient: Gradient {
                        GradientStop { position: 0; color: "#15405F" }
                        GradientStop { position: 1; color: "#0A1E33" }
                    }
                    border.width: lookItem.on ? 2 : 1
                    border.color: lookItem.on ? Tokens.sideAccent : Tokens.sideCardBorder
                    Rectangle {
                        visible: lookItem.modelData.id === "box"
                        anchors.centerIn: parent
                        width: sample.contentWidth + 10; height: sample.contentHeight + 2
                        color: Qt.rgba(0.06, 0.06, 0.08, 0.85)
                    }
                    // the sample word inside its box, a little smaller when it's long (Pozdravljeni)
                    Text {
                        id: sample
                        anchors.centerIn: parent
                        width: parent.width - (lookItem.modelData.id === "box" ? 14 : 8)
                        horizontalAlignment: Text.AlignHCenter
                        fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.floor(Theme.fs(13) * 0.6)
                        text: qsTr("Hello")
                        color: lookItem.modelData.id === "yellow" ? "#FFE14D" : "#FFFFFF"
                        style: lookItem.modelData.id === "box" ? Text.Normal : Text.Outline
                        styleColor: "#000000"
                        font.family: "Inter"; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
                    }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: qsTr("Subtitle look: %1").arg(lookItem.modelData.name)
                    Accessible.onPressAction: panel.player.setSubLook(lookItem.modelData.id)
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.player.setSubLook(lookItem.modelData.id) }
                }
                // Its name under it, on two lines if it has two words (Kasten
                // dahinter), a little smaller if one word is wider than the sample
                TextMetrics {
                    id: longestWord
                    text: lookItem.modelData.name.split(/\s+/).reduce((a, b) => b.length > a.length ? b : a, "")
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: lookItem.modelData.name
                    color: lookItem.on ? Tokens.sideAccent : Tokens.sideMuted
                    font.family: Theme.t.font; font.weight: lookItem.on ? Font.DemiBold : Font.Normal
                    font.pixelSize: Math.max(Math.floor(Theme.fs(10.5) * 0.8), Math.min(Theme.fs(10.5), Theme.fs(10.5) * (width - 2) / Math.max(1, longestWord.advanceWidth)))
                }
            }
        }
    }
    PanelSlider {
        label: qsTr("Size")
        valueText: Math.round(panel.player.subScale * 100) + "%"
        value: panel.player.subScale * 100; from: 50; to: 200; step: 5
        onMoved: (v) => panel.player.setSubScale(v / 100)
    }
    ChoiceLine {
        label: qsTr("Place")
        options: [{ label: qsTr("Bottom"), value: "bottom" }, { label: qsTr("Higher", "position"), value: "higher" }, { label: qsTr("Top"), value: "top" }]
        current: panel.player.subPlace
        onPicked: (v) => panel.player.setSubPlace(v)
    }

    PanelTitle { text: qsTr("Timing"); hint: panel.player.subDelay === 0 ? qsTr("on time") : (panel.player.subDelay > 0 ? qsTr("later by %1 s") : qsTr("earlier by %1 s")).arg(Math.abs(panel.player.subDelay).toFixed(1)) }
    Rectangle {
        width: parent.width; height: timing.implicitHeight + 20
        radius: Tokens.r
        color: Tokens.sideCard
        border.width: 1; border.color: Tokens.sideCardBorder
        Column {
            id: timing
            x: 10; y: 10; width: parent.width - 20
            spacing: 8
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10
                IconButton { text: "−0.1"; tip: qsTr("Earlier"); size: 30; ink: Tokens.sideText; hoverBg: Theme.t.sideHover; onClicked: panel.player.setSubDelay(panel.player.subDelay - 0.1) }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 70; horizontalAlignment: Text.AlignHCenter
                    text: (panel.player.subDelay > 0 ? "+" : panel.player.subDelay < 0 ? "−" : "") + Math.abs(panel.player.subDelay).toFixed(1) + " s"
                    color: Tokens.sideText
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                }
                IconButton { text: "+0.1"; tip: qsTr("Later"); size: 30; ink: Tokens.sideText; hoverBg: Theme.t.sideHover; onClicked: panel.player.setSubDelay(panel.player.subDelay + 0.1) }
            }
            // "The words came" early · late: side by side, or the words above
            // when the two choices need most of the row (Finnish, Indonesian…)
            Item {
                id: cameRow
                readonly property real choicesWidth: Math.max(116, cameChoices.allNeed + 5)
                readonly property bool stacked: choicesWidth > width - 90
                width: parent.width
                height: stacked ? cameWords.implicitHeight + 4 + cameChoices.itemHeight : Math.max(26, cameWords.implicitHeight)
                Text {
                    id: cameWords
                    y: cameRow.stacked ? 0 : (parent.height - height) / 2
                    width: cameRow.stacked ? parent.width : parent.width - cameRow.choicesWidth - 8
                    wrapMode: Text.WordWrap
                    text: qsTr("The words came")
                    color: Tokens.sideMuted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
                ChoiceRow {
                    id: cameChoices
                    x: parent.width - width
                    y: cameRow.stacked ? cameWords.implicitHeight + 4 : (parent.height - height) / 2
                    width: cameRow.stacked ? parent.width : cameRow.choicesWidth; itemHeight: 24
                    options: [{ label: qsTr("early"), value: 0.25 }, { label: qsTr("late"), value: -0.25 }]
                    current: null
                    onPicked: (v) => panel.player.setSubDelay(panel.player.subDelay + v)
                }
            }
        }
    }
    PanelSwitch {
        label: qsTr("A second language on top")
        detail: panel.player.secondarySid > 0 ? qsTr("Showing a second track above the first") : qsTr("For learning a language, or for two people")
        checked: VideoApp.settings.secondSubs === true || panel.player.secondarySid > 0
        onToggled: (on) => {
            VideoApp.set("secondSubs", on)
            if (on) {
                for (let i = 0; i < panel.tracks.length; ++i) if (panel.tracks[i].id !== panel.player.sid) { panel.player.setSecondarySubtitle(panel.tracks[i].id); break }
            } else panel.player.setSecondarySubtitle(0)
        }
    }
    Text {
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("SRT, ASS/SSA with their own fonts and effects, WebVTT, and the picture subtitles of DVDs and Blu-rays (VobSub, PGS).")
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
    }
}
