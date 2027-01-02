import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Welcome

// The install stick's first screen: what would you like to do? Install Zirah
// on this computer (recommended: the language, then Install Zirah inside this
// screen), try it from the stick (the language, then a guest desktop: no
// account, nothing kept), or keep Zirah on the stick to use on any computer
// (the usual first start, below). A Zirah already on a disk here can be
// repaired. Nothing on this computer changes until Zirah's place is chosen.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var d: Look.deep(Look.installHue)
    readonly property var found: Welcome.zirahFound || ({})

    component Tick: Row {
        property string text: ""
        property color ink: page.k.text
        property color mark: page.k.text
        spacing: 8
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.4; path: "M5 12.5l4.5 4.5L19 7.5"; color: parent.mark }
        Text { anchors.verticalCenter: parent.verticalCenter; text: parent.text; color: parent.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
    }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        // ---- the question, and the language it's asked in ----
        Item {
            id: head
            width: parent.width
            height: headCol.implicitHeight
            StepHeader {
                id: headCol
                width: Math.min(470, parent.width - langChip.width - 20)
                // From a DVD (or a virtual machine's DVD drive) the words follow the medium
                eyebrow: Welcome.medium === "disc" ? (Welcome.facts.version ? qsTr("ZIRAH %1 · FROM THE DVD").arg(Welcome.facts.version) : qsTr("ZIRAH · FROM THE DVD"))
                       : Welcome.facts.version ? qsTr("ZIRAH %1 · FROM THE USB STICK").arg(Welcome.facts.version) : qsTr("ZIRAH · FROM THE USB STICK")
                title: qsTr("What would you like to do?")
                sub: Welcome.medium === "disc" ? qsTr("This DVD can put Zirah on this computer, or let you try it first. Nothing on this computer changes until you choose where Zirah goes.")
                     : qsTr("This stick can put Zirah on this computer, or let you try it first. Nothing on this computer changes until you choose where Zirah goes.")
            }
            Rectangle {
                id: langChip
                anchors.right: parent.right; y: 4
                width: langRow.implicitWidth + 24; height: 32
                radius: Look.square ? 0 : Look.k.chipR
                color: langMouse.containsMouse ? Theme.c.hover : (Look.mono ? Look.paper : page.k.tile)
                border.width: 1; border.color: Look.mono ? Look.ink : page.k.tileBorder
                Row {
                    id: langRow
                    anchors.centerIn: parent
                    spacing: 7
                    PathIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 15; lineWidth: 1.9
                        path: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.4 2.5 3.6 5.5 3.6 9s-1.2 6.5-3.6 9 M12 3c-2.4 2.5-3.6 5.5-3.6 9s1.2 6.5 3.6 9"
                        color: page.k.text
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: page.host ? qsTr("%1 · %2 keyboard").arg(page.host.languageName).arg(page.host.keyboard.toUpperCase()) : ""
                        color: page.k.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                    }
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: "M6 9l6 6 6-6"; color: page.k.text }
                }
                MouseArea {
                    id: langMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: page.host.picker.open(qsTr("Language"), page.host.languageList, page.host.language, (v) => page.host.pickLanguage(v))
                }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Change the language")
            }
        }

        // ---- install, or try ----
        Row {
            id: cards
            y: head.height + 18
            width: parent.width
            // (down to the check line, or as tall as the cards' words and buttons need:
            // on a screen too short for them the page scrolls)
            height: Math.max(Math.max(installCol.implicitHeight, tryCol.implicitHeight) + 20 + 16 + 34 + 20,
                             page.height - y - 18 - checkLine.height - 12 - (repairLine.visible ? repairLine.height + 12 : 0) - 47)
            spacing: 16
            readonly property real half: (width - 16) / 2

            Deep {
                width: cards.half; height: parent.height
                hue: Look.installHue
                rings: [{ right: -70, top: -90, size: 240, width: 24 }]
                Column {
                    id: installCol
                    x: 22; y: 20
                    width: parent.width - 44
                    spacing: 12
                    Item {
                        width: parent.width; height: 112
                        // The stick going into a computer, and Zirah landing on its disk
                        Item {
                            width: 250; height: 112
                            Rectangle { x: 58; y: 14; width: 120; height: 76; radius: Look.square ? 0 : 7
                                        color: Look.mono ? Look.ink : Qt.rgba(1, 1, 1, 0.14); border.width: 2; border.color: Look.alpha(page.d.text, 0.75) }
                            Rectangle { x: 66; y: 22; width: 104; height: 60; radius: Look.square ? 0 : 3; color: Look.mono ? Look.ink : Qt.rgba(0, 0, 0, 0.25) }
                            MarkPic { x: 102; y: 36; size: 32; light: Look.mono }
                            Shape {
                                anchors.fill: parent
                                preferredRendererType: Shape.CurveRenderer
                                ShapePath { strokeWidth: 0; strokeColor: "transparent"; fillColor: Look.alpha(page.d.text, 0.75); PathSvg { path: "M44 96h148l-10-6H54z" } }
                                ShapePath { strokeWidth: 2; strokeColor: page.d.text; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                                            PathSvg { path: "M178 57h14m-4-4 4 4-4 4 M203 57h.5 M210 57h20" } }
                            }
                            Rectangle { x: 14; y: 58; width: 28; height: 13; radius: 2; color: page.d.text }
                            Rectangle { x: 42; y: 61; width: 9; height: 7; color: Look.alpha(page.d.text, 0.6) }
                            Rectangle { x: 196; y: 44; width: 40; height: 26; radius: Look.square ? 0 : 4; color: "transparent"; border.width: 2; border.color: page.d.text }
                        }
                        Rectangle {
                            anchors.right: parent.right; y: 0
                            width: recText.implicitWidth + 18; height: 22
                            radius: Look.square ? 0 : 11
                            color: page.d.chip
                            border.width: 1; border.color: page.d.chipBorder
                            Text { id: recText; anchors.centerIn: parent; text: qsTr("Recommended"); color: page.d.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("Install Zirah on this computer")
                        color: page.d.text
                        font.family: Look.mono ? Theme.t.font : (Theme.t.brandFont || Theme.t.font); font.pixelSize: Theme.fs(21); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        lineHeight: 1.3
                        text: qsTr("On its own disk, or in a space beside Windows. Your account, look and security are set up once, when Zirah first starts from the disk.")
                        color: page.d.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
                    }
                    Column {
                        spacing: 5
                        Tick { text: qsTr("The disk is encrypted, with a recovery key"); ink: page.d.text; mark: page.d.text }
                        Tick { text: qsTr("Updates and add-ons, like any installed Zirah"); ink: page.d.text; mark: page.d.text }
                    }
                }
                // A white button on the deep card
                Rectangle {
                    id: installBtn
                    x: 22; anchors.bottom: parent.bottom; anchors.bottomMargin: 20
                    width: installRow.implicitWidth + 36; height: 34
                    radius: Look.square ? 0 : Theme.t.pRadius
                    color: Look.mono ? Look.paper : "#FFFFFF"
                    border.width: Look.mono || Look.unix ? 2 : 0; border.color: Look.mono ? Look.paper : Qt.rgba(0, 0, 0, 0.2)
                    activeFocusOnTab: true
                    Rectangle { anchors.fill: parent; radius: parent.radius; color: installMouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : installMouse.containsMouse ? Qt.rgba(0, 0, 0, 0.06) : "transparent" }
                    Row {
                        id: installRow
                        anchors.centerIn: parent
                        spacing: 8
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Install Zirah"); color: Look.mono ? Look.ink : "#0F172A"; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; path: "M5 12h14 M13 6l6 6-6 6"; color: Look.mono ? Look.ink : "#0F172A" }
                    }
                    MouseArea { id: installMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.host.stickChoose("install") }
                    Keys.onReturnPressed: page.host.stickChoose("install")
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Install Zirah")
                }
            }

            Tile {
                big: true
                width: cards.half; height: parent.height
                Column {
                    id: tryCol
                    x: 22; y: 20
                    width: parent.width - 44
                    spacing: 12
                    // A desktop on a screen, from the stick
                    Item {
                        width: 250; height: 112
                        readonly property color ink: page.k.text
                        Rectangle { x: 40; y: 10; width: 170; height: 92; radius: Look.square ? 0 : 8
                                    color: Look.mono ? Look.paper : Look.dk ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05)
                                    border.width: 2; border.color: Look.alpha(parent.ink, 0.45) }
                        Rectangle { x: 41; y: 11; width: 168; height: 11; radius: Look.square ? 0 : 7; color: Look.alpha(parent.ink, 0.12) }
                        Rectangle { x: 62; y: 34; width: 76; height: 46; radius: Look.square ? 0 : 4; color: Look.mono ? Look.paper : page.k.accSoft; border.width: 2; border.color: page.k.acc }
                        Rectangle { x: 150; y: 34; width: 40; height: 20; radius: Look.square ? 0 : 3; color: Look.alpha(parent.ink, 0.12) }
                        Rectangle { x: 96; y: 88; width: 58; height: 8; radius: Look.square ? 0 : 4; color: Look.alpha(parent.ink, 0.2) }
                        Rectangle { x: 4; y: 64; width: 26; height: 12; radius: 2; color: Look.alpha(parent.ink, 0.7) }
                        Rectangle { x: 30; y: 67; width: 9; height: 6; color: Look.alpha(parent.ink, 0.45) }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: Welcome.medium === "disc" ? qsTr("Try Zirah from the DVD") : qsTr("Try Zirah from the stick")
                        color: page.k.text
                        font.family: Look.mono ? Theme.t.font : (Theme.t.brandFont || Theme.t.font); font.pixelSize: Theme.fs(21); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        lineHeight: 1.3
                        text: qsTr("The desktop and the apps, with no account to make. Nothing on this computer changes, and nothing you do is kept when you turn it off.")
                        color: page.k.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
                    }
                    Column {
                        spacing: 5
                        Tick { text: qsTr("Install Zirah waits on the desktop"); mark: Look.tone.ok.ink }
                        Tick { text: qsTr("Wi-Fi joined here is offered to the install"); mark: Look.tone.ok.ink }
                    }
                }
                Btn {
                    x: 22; anchors.bottom: parent.bottom; anchors.bottomMargin: 20
                    text: Welcome.state === "guest" ? qsTr("Getting it ready…") : qsTr("Try Zirah")
                    enabled: Welcome.state === ""
                    onClicked: page.host.stickChoose("try")
                }
            }
        }

        // ---- will Zirah work here? Zirah Doctor's check, from the stick (board PcCheck, door A) ----
        // Try Zirah, with "Will Zirah work on this computer?" open on the desktop:
        // it looks at each part for a minute, then asks for six short tries
        Rectangle {
            id: checkLine
            readonly property var h: Look.hue("#0D9488")
            y: cards.y + cards.height + 18
            width: parent.width
            height: 42
            radius: page.k.r
            color: checkMouse.containsMouse ? Look.alpha(page.k.acc, 0.06) : h.wash
            border.width: 1; border.color: h.line
            PathIcon {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                size: 18; lineWidth: 2
                path: "M5 5h14v10H5z M3 19h18 M9 10l2 2 4-4"
                color: checkLine.h.ink
            }
            Text {
                x: 44; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - checkText.width - 28
                elide: Text.ElideRight
                textFormat: Text.StyledText
                text: page.host && page.host.checkGoesOn ? qsTr("<b>The check goes on.</b> The stick started again for it: Try Zirah opens by itself, and Zirah Doctor carries on where it was.")
                                                        : qsTr("<b>Will Zirah work on this computer?</b> Try it, and Zirah Doctor looks at each part. About five minutes.")
                color: page.k.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
            Text {
                id: checkText
                anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                text: page.host && page.host.checkGoesOn ? qsTr("Opening…") : qsTr("Check this computer…")
                color: page.k.acc
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                font.underline: checkMouse.containsMouse
            }
            MouseArea {
                id: checkMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                enabled: Welcome.state === ""
                onClicked: page.host.stickChoose("check")
            }
            activeFocusOnTab: true
            Keys.onReturnPressed: page.host.stickChoose("check")
            Keys.onSpacePressed: page.host.stickChoose("check")
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Check this computer")
            Accessible.description: qsTr("Will Zirah work on this computer? Try it, and Zirah Doctor looks at each part.")
        }

        // ---- a Zirah on a disk here already ----
        Rectangle {
            id: repairLine
            visible: page.found.found === true
            y: checkLine.y + checkLine.height + 12
            width: parent.width
            height: 42
            radius: page.k.r
            color: Look.tone.info.soft
            border.width: Look.mono ? 1 : 0; border.color: Look.ink
            PathIcon {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                size: 18; lineWidth: 2
                path: "M4 7h16v10H4z M8 12h.01 M12 12h5"
                color: Look.tone.info.ink
            }
            Text {
                x: 44; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - repairText.width - 28
                elide: Text.ElideRight
                textFormat: Text.StyledText
                text: (page.found.beside ? qsTr("This computer already has <b>Zirah %1</b> on Disk %2, next to Windows.")
                                         : qsTr("This computer already has <b>Zirah %1</b> on Disk %2.")).arg(page.found.version || "").arg(page.found.disk || 1)
                color: page.k.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
            Text {
                id: repairText
                anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Repair it…")
                color: page.k.acc
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: page.host.stickChoose("repair") }
                Accessible.role: Accessible.Button
                Accessible.name: text
            }
        }
    }

    // ---- the foot: keep Zirah on the stick (today's first start) ----
    Footer {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M9 3h6v6H9z M7 9h10v9a3 3 0 0 1-3 3h-4a3 3 0 0 1-3-3z"
        text: ""
        // What went wrong (Try Zirah, Install Zirah)
        Text {
            visible: Welcome.error !== ""
            height: 32
            verticalAlignment: Text.AlignVCenter
            text: Welcome.error
            color: Look.tone.bad.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Text {
        visible: Welcome.medium === ""
        x: 26; y: foot.y + 15
        height: 32
        verticalAlignment: Text.AlignVCenter
        text: qsTr("Keep Zirah on this stick, to use on any computer…")
        color: keepMouse.containsMouse ? page.k.acc : page.k.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        font.underline: keepMouse.containsMouse
        MouseArea { id: keepMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.host.stickChoose("keep") }
        Accessible.role: Accessible.Button
        Accessible.name: text
    }
    // From a DVD or Ventoy nothing can be kept: where Zirah to take along comes from
    Text {
        visible: Welcome.medium !== ""
        x: 26; y: foot.y + 15
        width: parent.width - 52
        height: 32
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        text: qsTr("To keep Zirah with you, put it on a USB stick: USB Maker writes this same file.")
        color: page.k.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
    }
}
