import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// The picture: a phone video filmed sideways, a squashed picture, black bars,
// zooming in, colours; HDR films tone-mapped for this screen; and what's
// being played, decoded by what. Changes stay with this video.
SidePanel {
    id: panel
    required property var player
    title: qsTr("The picture")
    readonly property var pic: player.picture
    readonly property var vid: player.video
    property string barsNote: ""

    Item {
        width: parent.width; height: 28
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Turn"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        ChoiceRow {
            x: 64; width: parent.width - 64
            options: [{ label: "0°", value: 0 }, { label: "90°", value: 90 }, { label: "180°", value: 180 }, { label: "270°", value: 270 }]
            current: panel.pic.rotate
            onPicked: (v) => panel.player.setPicture("rotate", v)
        }
    }
    Item {
        width: parent.width; height: 28
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Flip"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        ChoiceRow {
            x: 64; width: parent.width - 64
            multi: true
            options: [{ label: qsTr("Left-right"), value: "flipH" }, { label: qsTr("Upside down"), value: "flipV" }]
            current: [panel.pic.flipH ? "flipH" : "", panel.pic.flipV ? "flipV" : ""]
            onPicked: (v) => panel.player.setPicture(v, !panel.pic[v])
        }
    }
    Item {
        width: parent.width; height: 28
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Shape"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        ChoiceRow {
            x: 64; width: parent.width - 64
            options: [{ label: qsTr("Auto"), value: "auto" }, { label: "16:9", value: "16:9" }, { label: "4:3", value: "4:3" }, { label: "21:9", value: "2.35:1" }, { label: qsTr("Fill", "a video: covers the whole window, its edges cut off"), value: "fill" }]
            current: panel.pic.aspect
            onPicked: (v) => panel.player.setPicture("aspect", v)
        }
    }
    PanelSwitch {
        label: qsTr("Crop black bars")
        detail: panel.barsNote !== "" ? panel.barsNote : qsTr("Finds bars filmed into the picture and cuts them off")
        checked: panel.pic.crop && panel.pic.crop.width > 0
        onToggled: (on) => {
            const found = VideoApp.cropBlackBars(on)
            panel.barsNote = on ? (found ? qsTr("Cropped to the picture inside the bars") : qsTr("None found in this video")) : ""
        }
    }
    PanelSlider {
        label: qsTr("Zoom")
        valueText: Math.round(panel.pic.zoom) + "%"
        value: panel.pic.zoom; from: 100; to: 300; step: 5
        onMoved: (v) => panel.player.setPicture("zoom", v)
    }
    Repeater {
        model: [{ k: "brightness", n: qsTr("Brightness") }, { k: "contrast", n: qsTr("Contrast") }, { k: "saturation", n: qsTr("Saturation") }, { k: "gamma", n: qsTr("Gamma") }]
        delegate: PanelSlider {
            required property var modelData
            label: modelData.n
            valueText: (panel.pic[modelData.k] > 0 ? "+" : "") + panel.pic[modelData.k]
            value: panel.pic[modelData.k]; from: -50; to: 50; step: 1; centered: true
            onMoved: (v) => panel.player.setPicture(modelData.k, v)
        }
    }

    // HDR
    Rectangle {
        visible: panel.vid.hdr !== undefined && panel.vid.hdr !== ""
        width: parent.width; height: hdrCol.implicitHeight + 20
        radius: Tokens.r
        color: Tokens.warnSoft
        border.width: 1; border.color: Tokens.warn
        Column {
            id: hdrCol
            x: 10; y: 10; width: parent.width - 20; spacing: 6
            Text {
                width: parent.width; wrapMode: Text.WordWrap
                text: VideoApp.softwareRender ? qsTr("%1 film, shown as it is: tone mapping needs a graphics chip").arg(panel.vid.hdr || "HDR")
                                              : qsTr("%1 film, tone-mapped for this screen").arg(panel.vid.hdr || "HDR")
                color: Tokens.warn
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold
            }
            Text {
                width: parent.width; wrapMode: Text.WordWrap
                text: qsTr("HDR films are mastered far brighter than most screens; their highlights are brought into this screen's range instead of turning flat and grey.")
                color: Tokens.sideMuted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }

    // What's playing
    Rectangle {
        width: parent.width; height: details.implicitHeight + 20
        radius: Tokens.r
        color: Tokens.sideCard
        border.width: 1; border.color: Tokens.sideCardBorder
        Column {
            id: details
            x: 10; y: 10; width: parent.width - 20; spacing: 4
            Repeater {
                model: [
                    { a: qsTr("Video"), b: (panel.vid.codec || "—") + (panel.vid.width ? " · " + panel.vid.width + " × " + panel.vid.height : "") },
                    { a: qsTr("Frames"), b: panel.vid.fps ? qsTr("%1 a second · %2 dropped").arg(Number(panel.vid.fps).toFixed(3).replace(/\.?0+$/, "")).arg(panel.vid.dropped || 0) : "—" },
                    { a: qsTr("Decoding"), b: panel.vid.hwdec ? qsTr("by the graphics chip (%1)").arg(panel.vid.hwdec) : qsTr("by the processor") },
                    { a: qsTr("Interlaced"), b: panel.pic.deinterlace === "no" ? qsTr("shown as it is") : qsTr("smoothed when it is (automatic)") }
                ]
                delegate: Row {
                    required property var modelData
                    width: details.width
                    Text { width: 74; text: modelData.a; color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    Text { width: parent.width - 74; wrapMode: Text.WordWrap; text: modelData.b; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                }
            }
        }
    }
    Row {
        spacing: 6
        PathIcon { property bool upright: true; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: Icons.rotate; color: Tokens.sideAccent }
        Text {
            text: qsTr("Back to the picture as it was made")
            color: Tokens.sideAccent
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            Accessible.role: Accessible.Button
            Accessible.name: text
            Accessible.onPressAction: { panel.player.resetPicture(); panel.barsNote = "" }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { panel.player.resetPicture(); panel.barsNote = "" } }
        }
    }
}
