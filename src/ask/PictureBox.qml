import QtQuick
import QtQuick.Window
import Zirah.Ui

// The professor's pictures under an answer (docs/design.md, "The professor's
// pictures"; the user's "Build it", 17 Dec 2026): Paint it, with how long it
// takes on this computer; the first time, what has to be downloaded and how
// big, with the person's OK; then the eight steps as they're painted, with
// Stop; then the picture with Save, Open in Paint and Copy.
//
//   paint  the answer offers Paint it (zirah-aid: the question asked for a picture)
//   pic    null, or {state: offer|getting|words|waiting|painting|finishing|done|failed|stopped,
//                    id, done, total, url, why, ms, saved}
Column {
    id: box
    property bool paint: false
    property var pic: null
    signal paintPressed()
    signal getPressed()
    signal notNowPressed()
    signal stopPressed()
    signal savePressed()
    signal paintAppPressed()
    signal copyPressed()
    signal showSavedPressed()
    spacing: 8

    readonly property var ps: (Ai.status && Ai.status.pictures) || ({})
    readonly property var addon: Ai.picturesAddon || ({})
    readonly property string st: pic ? pic.state : ""
    readonly property bool working: st === "words" || st === "waiting" || st === "painting" || st === "finishing"
    readonly property string estimate: Ai.aboutTime(ps.estimateSecs || 60)
    // The add-on can come only on a Zirah that takes add-ons
    readonly property bool addonNeeded: ps.painter !== true
    readonly property bool addonPossible: addon.system === true

    function gb(bytes) { return (Math.max(0, bytes || 0) / 1e9).toFixed(1) }

    // ---- Paint it, and how long it takes here
    Row {
        visible: box.paint && (box.st === "" || box.st === "stopped")
        spacing: 10
        PushButton {
            primary: true; fontSize: 13.5; padding: 14; height: 34
            icon: "M4 20c2 0 4-1 4-4 0-1.7 1.3-3 3-3s3 1.3 3 3M11 13l8.5-8.5a2.1 2.1 0 0 1 3 3L14 16"
            text: box.st === "stopped" ? qsTr("Paint it again") : qsTr("Paint it")
            onClicked: box.paintPressed()
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: box.st === "stopped" ? qsTr("You stopped the picture.")
                  : box.ps.ready ? qsTr("Takes %1 on this computer").arg(box.estimate)
                  : qsTr("First a one-time download")
            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    // ---- The first time: what comes, how big, with the person's OK
    Rectangle {
        visible: box.st === "offer" || box.st === "getting"
        width: Math.min(parent.width, 460)
        height: offer.implicitHeight + 28
        radius: Look.r
        color: Look.aiSoft
        border.width: 1; border.color: Look.aiLine
        Column {
            id: offer
            x: 14; y: 14
            width: parent.width - 28
            spacing: 10
            Row {
                spacing: 10
                Rectangle {
                    width: 34; height: 34; radius: Look.square ? 0 : 9
                    color: Look.mono ? Look.paper : Look.aiMid
                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                    PathIcon {
                        anchors.centerIn: parent; size: 18; lineWidth: 2
                        color: Look.mono ? Look.ink : "#FFFFFF"
                        path: "M4 20c2 0 4-1 4-4 0-1.7 1.3-3 3-3s3 1.3 3 3M11 13l8.5-8.5a2.1 2.1 0 0 1 3 3L14 16"
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text {
                        text: qsTr("Pictures, painted on this computer")
                        color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                    }
                    Text {
                        text: qsTr("Z-Image-Turbo and stable-diffusion.cpp · nothing leaves it")
                        color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
            Text {
                visible: box.st === "offer"
                width: parent.width
                wrapMode: Text.Wrap
                text: (box.addonNeeded && !box.addonPossible)
                      ? qsTr("Pictures come as an add-on on an installed Zirah; this copy can’t fetch add-ons.")
                      : (box.ps.textInstalled
                         ? qsTr("The professor needs his painting kit first: a one-time download of %1 GB. Then a picture takes %2 here, walled off like his AI, with no internet.")
                               .arg(box.gb(box.ps.needBytes)).arg(box.estimate)
                         : qsTr("The professor needs his painting kit first: a one-time download of %1 GB, with %2 to read your words. Then a picture takes %3 here, walled off like his AI, with no internet.")
                               .arg(box.gb(box.ps.needBytes)).arg(box.ps.textName || "Qwen3 4B").arg(box.estimate))
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.1
            }
            // Coming: the add-on, then each file
            Column {
                visible: box.st === "getting"
                width: parent.width
                spacing: 6
                readonly property var dl: (Ai.status && Ai.status.download) || ({})
                readonly property bool addonComing: box.addonNeeded && (box.addon.state === "installing" || box.addon.state === "waiting")
                readonly property bool failed: dl.state === "failed" || (box.addon.error || "") !== ""
                readonly property var file: {
                    const files = (box.ps.files || []).concat([{ id: box.ps.text, name: box.ps.textName }])
                    return files.find(f => f.id === dl.id) || null
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: parent.failed ? (box.addon.error || parent.dl.error || qsTr("The download stopped."))
                          : parent.addonComing ? qsTr("Getting the painting add-on… %1%").arg(box.addon.progress || 0)
                          : parent.file ? (parent.dl.state === "checking" ? qsTr("Checking %1…").arg(parent.file.name)
                                           : parent.dl.state === "waiting" ? qsTr("%1 waits for a connection that isn’t metered").arg(parent.file.name)
                                           : qsTr("Downloading %1… %2 of %3 GB").arg(parent.file.name).arg(box.gb(parent.dl.done)).arg(box.gb(parent.dl.total)))
                          : qsTr("Getting ready…")
                    color: parent.failed ? Look.tone("bad").ink : Look.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Rectangle {
                    visible: !parent.failed
                    width: parent.width; height: 6; radius: Look.square ? 0 : 3
                    color: Look.track
                    Rectangle {
                        height: parent.height; radius: parent.radius
                        color: Look.mono ? Look.ink : Look.aiMid
                        width: parent.width * Math.max(0.02, Math.min(1, parent.parent.addonComing ? (box.addon.progress || 0) / 100
                                                                        : parent.parent.dl.total > 0 ? parent.parent.dl.done / parent.parent.dl.total : 0))
                        Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durSlow } }
                    }
                }
                Text {
                    visible: !parent.failed && (box.ps.coming || []).length > 0
                    text: (box.ps.coming || []).length === 1 ? qsTr("Then one more file") : qsTr("Then %n more files", "", (box.ps.coming || []).length)
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Row {
                spacing: 8
                PushButton {
                    visible: box.st === "offer" && !(box.addonNeeded && !box.addonPossible)
                    primary: true; fontSize: 13; padding: 14; height: 32
                    text: qsTr("Download %1 GB").arg(box.gb(box.ps.needBytes))
                    onClicked: box.getPressed()
                }
                PushButton {
                    visible: box.st === "getting" && ((Ai.status.download || {}).state === "failed" || (box.addon.error || "") !== "")
                    primary: true; fontSize: 13; padding: 14; height: 32
                    text: qsTr("Try again")
                    onClicked: box.getPressed()
                }
                PushButton {
                    fontSize: 13; padding: 14; height: 32
                    text: box.st === "getting" ? qsTr("Stop") : (box.addonNeeded && !box.addonPossible) ? qsTr("Close") : qsTr("Not now")
                    onClicked: box.st === "getting" ? box.stopPressed() : box.notNowPressed()
                }
            }
        }
    }

    // ---- Painting: where it will be, and the eight steps
    Rectangle {
        id: easel
        visible: box.working
        width: Math.min(parent.width, 300); height: width
        radius: Look.r
        color: Look.quote
        border.width: 1; border.color: Look.dashed
        clip: true
        // A slow light across the canvas while he paints (none with Reduce motion)
        Rectangle {
            visible: !Theme.reduceMotion && !Look.mono
            width: parent.width * 0.6; height: parent.height * 2
            y: -parent.height / 2
            rotation: 20
            opacity: 0.5
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "transparent" }
                GradientStop { position: 0.5; color: Look.aiSoft }
                GradientStop { position: 1; color: "transparent" }
            }
            NumberAnimation on x {
                running: easel.visible && !Theme.reduceMotion
                from: -easel.width; to: easel.width; duration: 2400; loops: Animation.Infinite
            }
        }
        Column {
            anchors.centerIn: parent
            spacing: 8
            PathIcon {
                anchors.horizontalCenter: parent.horizontalCenter
                size: 30; lineWidth: 1.8; color: Look.muted
                path: "M4 20c2 0 4-1 4-4 0-1.7 1.3-3 3-3s3 1.3 3 3M11 13l8.5-8.5a2.1 2.1 0 0 1 3 3L14 16"
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: box.st === "words" ? qsTr("Thinking what to paint…")
                      : box.st === "waiting" ? qsTr("Getting the brushes ready…")
                      : box.st === "finishing" ? qsTr("Finishing the picture…")
                      : qsTr("Painting… step %1 of %2").arg(Math.min((box.pic?.done || 0) + 1, box.pic?.total || 8)).arg(box.pic?.total || 8)
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
            }
        }
    }
    Row {
        visible: box.working
        width: easel.width
        spacing: 3
        Repeater {
            model: (box.pic && box.pic.total) || 8
            delegate: Rectangle {
                required property int index
                width: (easel.width - 3 * (((box.pic && box.pic.total) || 8) - 1)) / ((box.pic && box.pic.total) || 8)
                height: 6; radius: Look.square ? 0 : 3
                color: (box.st === "finishing" || (box.st === "painting" && index < (box.pic?.done || 0)))
                       ? (Look.mono ? Look.ink : Look.aiMid) : Look.track
                Behavior on color { enabled: !Theme.reduceMotion; ColorAnimation { duration: Theme.durSlow } }
            }
        }
    }
    Row {
        visible: box.working
        width: easel.width
        Text {
            width: parent.width - stopLink.implicitWidth
            wrapMode: Text.Wrap
            text: box.ps.chatResting ? qsTr("Questions wait until it’s done: this computer doesn’t have the memory for both.")
                                     : qsTr("Takes %1 here. You can keep asking meanwhile.").arg(box.estimate)
            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
        Text {
            id: stopLink
            text: qsTr("Stop")
            color: Look.mono ? Look.ink : Theme.t.accent
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            font.underline: stopMouse.containsMouse || Look.mono
            Accessible.role: Accessible.Button
            Accessible.name: text
            MouseArea {
                id: stopMouse
                anchors.fill: parent; anchors.margins: -6
                hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: box.stopPressed()
            }
        }
    }

    // ---- The picture
    Rectangle {
        visible: box.st === "done"
        width: Math.min(box.width, 360) + 2; height: width
        color: "transparent"
        border.width: 1; border.color: Look.line
        Image {
            x: 1; y: 1
            width: parent.width - 2; height: width
            source: box.st === "done" ? box.pic.url : ""
            fillMode: Image.PreserveAspectFit
            sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
            smooth: true; mipmap: true
            asynchronous: true
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("The professor’s picture")
        }
        // Said on the picture too (the file carries it as well: aimark.h)
        Rectangle {
            x: 9; y: parent.height - height - 9
            width: aiTag.implicitWidth + 14; height: aiTag.implicitHeight + 6
            radius: height / 2
            color: Qt.rgba(0, 0, 0, .55)
            Text {
                id: aiTag
                anchors.centerIn: parent
                text: qsTr("Made by AI")
                color: "#FFFFFF"
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
            }
        }
    }
    Row {
        visible: box.st === "done"
        spacing: 8
        PushButton {
            fontSize: 13; padding: 14; height: 32
            text: box.pic && box.pic.saved ? qsTr("Saved") : qsTr("Save")
            enabled: !(box.pic && box.pic.saved)
            onClicked: box.savePressed()
        }
        PushButton { fontSize: 13; padding: 14; height: 32; text: qsTr("Open in Paint"); onClicked: box.paintAppPressed() }
        PushButton { fontSize: 13; padding: 14; height: 32; text: qsTr("Copy"); onClicked: box.copyPressed() }
    }
    Row {
        visible: box.st === "done"
        spacing: 6
        Text {
            text: box.pic && box.pic.saved ? qsTr("Saved in Pictures › Professor")
                  : qsTr("Painted on this computer in %1 s · kept until you log out unless you save it").arg(Math.round((box.pic && box.pic.ms || 0) / 1000))
            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
        Text {
            visible: !!(box.pic && box.pic.saved)
            text: qsTr("Show in Files")
            color: Look.mono ? Look.ink : Theme.t.accent
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
            font.underline: showMouse.containsMouse || Look.mono
            MouseArea { id: showMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: box.showSavedPressed() }
        }
    }

    // ---- It couldn't
    Rectangle {
        visible: box.st === "failed"
        width: Math.min(parent.width, 460)
        height: failRow.implicitHeight + 16
        radius: Look.ir
        color: Look.tone("bad").soft
        border.width: 1; border.color: Look.tone("bad").line
        Row {
            id: failRow
            x: 10; y: 8
            width: parent.width - 20
            spacing: 8
            PathIcon { size: 14; lineWidth: 2.2; color: Look.tone("bad").ink; path: Look.icons.warn }
            Text {
                width: parent.width - 22 - againLink.implicitWidth - 16
                text: box.pic ? box.pic.why : ""
                wrapMode: Text.Wrap
                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Text {
            id: againLink
            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Try again")
            color: Look.mono ? Look.ink : Theme.t.accent
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            font.underline: againMouse.containsMouse || Look.mono
            MouseArea { id: againMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: box.paintPressed() }
        }
    }
}
