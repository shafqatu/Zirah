import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.InstallZirah

// Step 3, Secure Boot. Whenever the computer can do Secure Boot, on or off
// now, Install Zirah queues Zirah's key, and at the next start the
// computer's own blue screen (MokManager) asks once to trust it: so turning
// Secure Boot on later just works. This shows that screen as it really is
// (the countdown first, then the menus, in order) and the one-time code to
// type there. No question when the key is trusted here already (enrolled
// from the stick) or the computer has no Secure Boot at all.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property bool capable: Setup.facts.secureBootCapable === true
    readonly property bool sbOn: Setup.facts.secureBoot === true
    readonly property bool trusted: Setup.facts.mokEnrolled === true
    // The blue screen asks at the next start
    readonly property bool asks: capable && !trusted
    readonly property var deep: Look.deep(Look.installHue)
    readonly property string model: host && host.disk ? host.disk.model : ""
    readonly property bool beside: host && host.mode === "beside"
    // Choose my own: the parts chosen to go (red when something goes), another system kept for the menu
    readonly property bool own: host && host.mode === "own"
    readonly property bool ownRemoves: own && host.own.removed.length > 0
    readonly property bool otherKept: beside || (own && (host.own.systemsKept().length > 0 || (!host.own.windowsGoes && !!host.own.win)))
    readonly property string spaced: Setup.code.split("").join(" ")

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        Column {
            width: parent.width
            spacing: 14

            StepHeader {
                width: parent.width
                eyebrow: page.host ? page.host.eyebrow(3, qsTr("Secure Boot")) : ""
                title: page.asks ? qsTr("One question at the next start") : qsTr("No questions at the next start")
                sub: !page.capable ? qsTr("This computer has no Secure Boot, so it starts Zirah without asking.")
                     : page.trusted ? qsTr("This computer trusts Zirah’s key already (you said yes to it when the stick first started), so it starts Zirah without asking.")
                     : page.sbOn ? qsTr("This computer starts only what it trusts. Zirah brings its own key, and the computer asks you once to trust it.")
                     : qsTr("Secure Boot is off now. Zirah gets this PC ready in case you turn it on: the computer asks you once to trust Zirah’s key.")
            }

            Row {
                width: parent.width
                height: Math.max(254, codeCard.height)
                spacing: 20
                // The computer's screen at the next start
                Item {
                    width: 404; height: parent.height
                    Rectangle {
                        id: bezel
                        width: 404; height: 234
                        radius: page.k.ir
                        color: Look.mok.bezel
                        border.width: Qt.color(Look.mok.bezelLine).a > 0 ? (Look.mono ? 2 : 1) : 0
                        border.color: Look.mok.bezelLine
                        Rectangle {
                            x: 10; y: 10
                            width: parent.width - 20; height: 214
                            color: Look.mono ? "#000000" : "#101114"
                            // First, a countdown: a key within 10 seconds opens the menus
                            MokScreen {
                                visible: page.asks
                                anchors.fill: parent
                                title: "Shim UEFI key management"
                                centre: "Press any key to perform MOK management"
                                corner: "Booting in 10 seconds"
                                fontSize: 10.5
                            }
                            // The countdown's mark: press a key now
                            Rectangle {
                                visible: page.asks
                                anchors.right: parent.right; anchors.rightMargin: 12
                                anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                                width: keyCap.implicitWidth + 18; height: 24
                                radius: page.k.boxR + 2
                                color: Look.mono ? Look.paper : "#FBE6A0"
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                Text {
                                    id: keyCap
                                    anchors.centerIn: parent
                                    text: qsTr("Press a key now")
                                    color: Look.mono ? Look.ink : "#3A2A05"
                                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold
                                }
                            }
                            // No question: the start menu, picking Zirah
                            Column {
                                visible: !page.asks
                                anchors.centerIn: parent
                                width: 220
                                spacing: 4
                                Rectangle {
                                    width: parent.width; height: 26
                                    color: Look.mono ? "#FFFFFF" : Qt.rgba(227 / 255, 182 / 255, 77 / 255, 0.25)
                                    Rectangle { visible: !Look.mono; width: 3; height: parent.height; color: "#DDAE48" }
                                    Text { x: 12; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Zirah %1").arg(Setup.facts.version || ""); color: Look.mono ? "#000000" : "#FBE6A0"; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                }
                                Text { visible: page.otherKept; x: 12; text: page.own && (!page.host.own.win || page.host.own.windowsGoes) ? (page.host.own.systemsKept()[0] || "") : qsTr("Windows"); color: "#C9CED6"; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
                            }
                        }
                    }
                    // The stand: a trapezoid, then its foot
                    Shape {
                        preferredRendererType: Shape.CurveRenderer
                        x: (404 - 64) / 2; y: 234
                        width: 64; height: 14
                        ShapePath {
                            fillColor: Look.mok.stand
                            strokeColor: "transparent"
                            PathSvg { path: "M14 0h36l14 14H0z" }
                        }
                    }
                    Rectangle { x: (404 - 150) / 2; y: 248; width: 150; height: 5; radius: Look.square ? 0 : 3; color: Look.mok.stand }
                }
                // The code
                Deep {
                    id: codeCard
                    width: parent.width - 404 - 20
                    // (taller when its words need it: German in a 960-wide window)
                    height: Math.max(254, codeCol.y + codeCol.implicitHeight + 12 + 11 + Math.max(55, codeFoot.height + 14))
                    hue: Look.installHue
                    Column {
                        id: codeCol
                        x: 20; y: 18
                        width: parent.width - 40
                        spacing: 10
                        Text {
                            text: page.asks ? qsTr("YOUR ONE-TIME CODE") : !page.capable ? qsTr("NO SECURE BOOT HERE") : qsTr("ZIRAH’S KEY IS TRUSTED")
                            color: page.deep.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                        }
                        Digits {
                            visible: page.asks
                            code: Setup.code
                            fill: Look.mono ? Look.ink : Qt.rgba(1, 1, 1, 0.12)
                            edge: Look.mono ? Look.paper : Qt.rgba(1, 1, 1, 0.28)
                            ink: page.deep.text
                            boxWidth: Math.min(44, (parent.width - 40) / 6)
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            lineHeight: 1.3
                            text: page.asks ? qsTr("For this computer, this once. You type it where the blue screen asks for a password. The last page shows it again.")
                                  : !page.capable ? qsTr("Nothing to type: Zirah starts by itself.")
                                  : qsTr("Nothing to type: Zirah starts by itself, with Secure Boot on or off.")
                            color: page.deep.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    Rectangle { x: 20; y: codeFoot.y - 11; width: parent.width - 40; height: 1; color: page.deep.track }
                    Row {
                        id: codeFoot
                        x: 20; y: parent.height - Math.max(55, height + 14)
                        width: parent.width - 40
                        spacing: 8
                        PathIcon { y: 1; size: 16; lineWidth: 2.2; path: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5"; color: page.deep.text }
                        Text {
                            width: parent.width - 24
                            wrapMode: Text.Wrap
                            lineHeight: 1.15
                            text: !page.asks ? qsTr("Zirah is still sealed and checked at every start.")
                                  : page.sbOn ? qsTr("It happens once. Then Zirah starts with Secure Boot on.")
                                  : qsTr("It happens once. Turn Secure Boot on whenever you like after that.")
                            color: page.deep.text
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                    }
                }
            }

            Row {
                visible: page.asks
                width: parent.width
                spacing: 10
                Text { id: thatScreen; text: qsTr("On that screen"); color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                // (on as many lines as it needs beside the heading)
                Text { anchors.top: parent.top; anchors.topMargin: Math.max(0, thatScreen.baselineOffset - baselineOffset); width: Math.max(0, parent.width - thatScreen.width - 10); wrapMode: Text.Wrap; text: qsTr("Press a key within 10 seconds, then use the arrow keys and Enter; the mouse doesn’t work there."); color: page.k.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }

            // The screens after the countdown, in order, as the firmware draws them
            Row {
                id: steps
                visible: page.asks
                width: parent.width
                spacing: 8
                Repeater {
                    // (the screen's own words stay in English, as MokManager's are)
                    model: [
                        { title: "Perform MOK management", items: [["Continue boot", false], ["Enroll MOK", true], ["Enroll key from disk", false], ["Enroll hash from disk", false]],
                          say: qsTr("Choose"), key: "Enroll MOK" },
                        { title: "[Enroll MOK]", items: [["View key 0", false], ["Continue", true]], say: qsTr("Choose"), key: "Continue" },
                        { title: "Enroll the key(s)?", items: [["No", false], ["Yes", true]], say: qsTr("Choose"), key: "Yes" },
                        { title: "Enroll the key(s)?", field: "Password:", say: qsTr("Type the code"), key: page.spaced },
                        { title: "Perform MOK management", items: [["Reboot", true], ["Enroll key from disk", false], ["Enroll hash from disk", false]],
                          say: qsTr("Choose"), key: "Reboot" }
                    ]
                    delegate: Tile {
                        id: screen
                        required property var modelData
                        required property int index
                        width: (steps.width - 4 * steps.spacing) / 5
                        height: 150
                        clip: true
                        TopRounded {
                            x: 1; y: 1
                            width: parent.width - 2; height: 92
                            radius: Math.max(0, screen.radius - 1)
                            color: Look.mok.bg
                            MokScreen {
                                anchors.fill: parent
                                title: screen.modelData.title
                                items: screen.modelData.items || []
                                field: screen.modelData.field || ""
                                fontSize: 7
                            }
                        }
                        Row {
                            x: 10; y: 92 + 9
                            spacing: 8
                            Rectangle {
                                width: 20; height: 20
                                radius: Look.square ? 0 : 10
                                color: page.k.accFill
                                Text { anchors.centerIn: parent; text: String(screen.index + 1); color: Look.mono ? Look.paper : "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                            }
                            Column {
                                spacing: 3
                                Text { height: 20; verticalAlignment: Text.AlignVCenter; text: screen.modelData.say; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                                Rectangle {
                                    width: Math.min(screen.width - 48, key.implicitWidth + 12); height: key.implicitHeight + 2
                                    radius: page.k.boxR
                                    color: Look.mono ? Look.paper : Look.dk ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06)
                                    border.width: 1
                                    border.color: Look.mono ? Look.ink : Look.dk ? Qt.rgba(1, 1, 1, 0.2) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.15)
                                    Text { id: key; anchors.centerIn: parent; text: screen.modelData.key; color: page.k.text; font.family: Look.k.mono; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                                }
                            }
                        }
                    }
                }
            }

            // If the 10 seconds run out: shim has used the request up by then
            Row {
                visible: page.asks
                width: parent.width
                spacing: 8
                PathIcon { y: 1; size: 15; lineWidth: 2; path: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7.5v5l3 2"; color: page.k.muted }
                Text {
                    width: parent.width - 24
                    wrapMode: Text.Wrap
                    lineHeight: 1.15
                    text: page.sbOn ? qsTr("Missed the 10 seconds? The blue screen comes back by itself, without Enroll MOK: choose Enroll key from disk, then ESP, EFI, zirah, zirah-mok.der, then Continue, Yes and Reboot.")
                                    : qsTr("Missed the 10 seconds? Zirah starts anyway. If you turn Secure Boot on later, the blue screen asks then: choose Enroll key from disk, then ESP, EFI, zirah, zirah-mok.der.")
                    color: page.k.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        text: page.beside ? qsTr("Next: Zirah makes Windows smaller and installs beside it. About 6 minutes.")
              : page.own ? qsTr("Next: Zirah makes the changes you checked on %1 and installs. About 6 minutes.").arg(page.model)
              : qsTr("Next: Zirah erases %1 and installs. About 6 minutes.").arg(page.model)
        Btn { text: qsTr("Back"); onClicked: page.host.backward("secureboot") }
        Btn {
            text: page.beside ? qsTr("Install beside Windows") : page.own ? qsTr("Install") : qsTr("Erase and install")
            kind: page.beside || (page.own && !page.ownRemoves) ? "primary" : "danger"
            pad: 20
            enabled: !!(page.host && page.host.disk)
            onClicked: page.host.startInstall()
        }
    }
}
