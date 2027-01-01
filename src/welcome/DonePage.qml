import QtQuick
import Zirah.Ui
import Zirah.Welcome

// Step 8, Done: "You're all set" on a deep card, what Zirah sets up (each
// row opens its step again), and the board's tip. "Start using your
// computer" sets the PIN, makes the account and sets everything, then logs
// you in; the card says how far it got, and why if it stopped.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var h: host || ({})
    readonly property string phase: Welcome.state
    readonly property bool busy: phase === "pin" || phase === "account" || (phase === "ready" && Welcome.session && greeterState !== "error")
    readonly property string greeterState: Welcome.session && phase === "ready" ? Greeter.state : ""
    readonly property string greeterMessage: Welcome.session && phase === "ready" ? Greeter.message : ""
    readonly property var d: Look.deep(Look.doneHue)

    readonly property var rows: {
        const h = page.h
        if (!page.host) return []
        const enc = h.encrypted
        return [
            { step: "account", hue: "#6366F1", label: qsTr("Your account"), d: "M12 12a4 4 0 1 0 0-8a4 4 0 1 0 0 8z M4 21c1-4 4.5-6 8-6s7 2 8 6",
              value: qsTr("%1 · %2 · administrator").arg(h.fullName.trim()).arg(h.userName) },
            { step: "region", hue: "#22C55E", label: qsTr("Language & region"), d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.4 2.5 3.6 5.5 3.6 9s-1.2 6.5-3.6 9",
              value: [h.languageName, qsTr("%1 keyboard").arg(h.keyboard.toUpperCase()), h.zoneName].join(" · ") },
            { step: "security", hue: "#16A34A", label: qsTr("Security"), d: "M12 3l7 3v5c0 4.5-3 8.5-7 10c-4-1.5-7-5.5-7-10V6z",
              value: h.needsPassword ? (h.level === "strict" ? qsTr("Strict, with a start-up password") : qsTr("Standard, with a start-up password"))
                   : h.level === "strict" ? (enc ? qsTr("Strict, with a start-up PIN") : qsTr("Strict")) : qsTr("Standard") },
            { step: "key", hue: "#3B82F6", label: qsTr("Recovery key"), d: "M15 7a4 4 0 1 0-3.7 5.5L4 19.8V21h3v-2h2v-2h2l1.5-1.5A4 4 0 0 0 15 7z",
              value: !enc ? qsTr("Not needed: the disk isn’t encrypted") : h.keyKept ? qsTr("Made, and kept safe") : qsTr("Not made: %1").arg(Welcome.keyError) },
            { step: "look", hue: "#EC4899", label: qsTr("Look"), d: "M12 3a9 9 0 0 0 0 18c1.1 0 2-.9 2-2 0-1.1.9-2 2-2h2.4A4.6 4.6 0 0 0 22 9.8C22 6 17.5 3 12 3z",
              value: Theme.displayName(h.theme, h.dark) + (h.theme === "Frosted" && h.accent ? qsTr(", own accent") : "") },
            { step: "browser", hue: "#EA580C", label: qsTr("Web browser"), d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.4 2.5 3.6 5.5 3.6 9s-1.2 6.5-3.6 9 M12 3c-2.4 2.5-3.6 5.5-3.6 9s1.2 6.5 3.6 9",
              value: h.browser === "firefox" || !h.browser ? qsTr("Firefox") + (h.webApps ? qsTr(" · web apps too") : "")
                   : qsTr("%1, downloaded after setup").arg(h.browserName) + (h.webApps ? qsTr(" · web apps too") : "") },
            { step: "privacy", hue: "#D97706", label: qsTr("Privacy"), d: "M12 21s-7-6.3-7-11.5a7 7 0 0 1 14 0C19 14.7 12 21 12 21z",
              value: (h.camera !== false ? qsTr("Camera on, apps ask") : qsTr("Camera off")) + " · " + (h.mic !== false ? qsTr("microphone on, apps ask") : qsTr("microphone off")) },
            { step: "updates", hue: "#0EA5E9", label: qsTr("Updates"), d: "M12 3v10 M8 9l4 4 4-4 M4 15v5h16v-5",
              value: h.updates === "ask" ? qsTr("Ask me first") : h.updates === "manual" ? qsTr("Only when I check") : qsTr("By themselves") },
            { step: "ai", hue: "#9333EA", label: qsTr("Professor"), d: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z M19 16l.8 2.2L22 19l-2.2.8L19 22l-.8-2.2L16 19l2.2-.8z",
              value: h.aiOn && h.aiModelName ? qsTr("On · %1 downloads after setup").arg(h.aiModelName) : qsTr("Off") }
        ]
    }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        Deep {
            id: hero
            width: parent.width
            height: 132
            hue: Look.doneHue
            rings: [{ right: -30, top: -50, size: 180, width: 20 }, { right: 90, top: 70, size: 100, width: 10 }]
            Rectangle {
                x: 24; anchors.verticalCenter: parent.verticalCenter
                width: 64; height: 64; radius: Look.square ? 0 : 32
                color: page.d.chip
                border.width: 1; border.color: page.d.chipBorder
                PathIcon {
                    anchors.centerIn: parent
                    visible: !page.busy
                    size: 30; lineWidth: 2.6
                    path: Welcome.error !== "" ? "M12 8v5 M12 16h.01" : "M5 12l4 4l10-10"
                    color: page.d.text
                }
                // Working: a ring going round
                Item {
                    anchors.centerIn: parent
                    visible: page.busy
                    width: 30; height: 30
                    Repeater {
                        model: 8
                        delegate: Rectangle {
                            required property int index
                            x: 15 + 11 * Math.cos(index * Math.PI / 4) - 2.5
                            y: 15 + 11 * Math.sin(index * Math.PI / 4) - 2.5
                            width: 5; height: 5; radius: 2.5
                            color: page.d.text
                            opacity: 0.25 + 0.75 * (((index - spin.phase) % 8 + 8) % 8) / 7
                        }
                    }
                    Timer { id: spin; property int phase: 0; interval: 110; repeat: true; running: page.busy; onTriggered: phase = (phase + 1) % 8 }
                }
            }
            Column {
                x: 108; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 24
                spacing: 4
                Text {
                    text: page.host ? page.host.stepText("done") : ""
                    color: page.d.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Text {
                    text: page.phase === "ready" && !Welcome.session ? qsTr("Your account is ready")
                        : page.busy ? (page.phase === "pin" ? (page.h.needsPassword ? qsTr("Setting your start-up password…") : qsTr("Setting your PIN…"))
                                       : page.phase === "account" ? qsTr("Setting up your computer…") : qsTr("Logging you in…"))
                        : qsTr("You’re all set")
                    color: page.d.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: page.phase === "ready" && !Welcome.session ? qsTr("Log in as %1 from the login screen. (Welcome wasn’t started by greetd, so it can’t log you in itself.)").arg(page.h.userName)
                        : page.phase === "pin" ? (page.h.needsPassword ? qsTr("The disk is learning your start-up password; the key it opened with until now goes.")
                                                                      : qsTr("The security chip is learning your start-up PIN."))
                        : page.phase === "account" ? qsTr("Making your account, then your language, keyboard, time zone and security level.")
                        : page.phase === "ready" ? qsTr("Your desktop opens in a moment, in the look you chose.")
                        : qsTr("Here’s what Zirah sets up when you start. Something to change? Click it.")
                    color: page.d.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }

        // What went wrong, or what didn't take
        Rectangle {
            id: problem
            visible: Welcome.error !== "" || page.greeterState === "error"
            y: hero.height + 12
            width: parent.width
            height: visible ? problemText.implicitHeight + 20 : 0
            radius: page.k.rowR
            color: Look.tone.bad.soft
            border.width: 1; border.color: Look.tone.bad.line
            Text {
                id: problemText
                x: 12; y: 10
                width: parent.width - 24
                wrapMode: Text.Wrap
                text: page.greeterState === "error" ? qsTr("Your account is made, but logging in didn’t work: %1").arg(page.greeterMessage) : Welcome.error
                color: Look.tone.bad.ink
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
            }
        }

        Tile {
            id: summary
            y: hero.height + 12 + (problem.visible ? problem.height + 10 : 0)
            width: parent.width
            height: page.rows.length * 44 + 4
            big: true
            Column {
                y: 2; width: parent.width
                Repeater {
                    model: page.rows
                    delegate: Item {
                        id: row
                        required property var modelData
                        required property int index
                        width: parent.width; height: 44
                        readonly property bool canOpen: page.phase === "" && !page.busy
                        Rectangle {
                            anchors.fill: parent; anchors.margins: 3
                            radius: page.k.rowR
                            color: rowMouse.containsMouse && row.canOpen ? Theme.c.hover : "transparent"
                        }
                        IconBox {
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            width: 30; height: 30; iconSize: 16
                            color: Look.mono ? Look.paper : Look.dk ? Look.alpha(row.modelData.hue, 0.2) : Look.hue(row.modelData.hue).soft
                            ink: Look.hue(row.modelData.hue).ink
                            path: row.modelData.d
                        }
                        Text {
                            x: 54; anchors.verticalCenter: parent.verticalCenter
                            width: 210 - x - 8   // up to the value: long names shrink a little, then end in …
                            elide: Text.ElideRight
                            fontSizeMode: Text.HorizontalFit; minimumPixelSize: Theme.fs(10.5)
                            text: row.modelData.label
                            color: page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        Text {
                            x: 210; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - 80
                            elide: Text.ElideRight
                            text: row.modelData.value
                            color: page.k.text
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                        }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                            visible: row.canOpen
                            text: qsTr("Change")
                            color: page.k.acc
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                        Rectangle { visible: row.index > 0; x: 14; width: parent.width - 28; height: 1; color: page.k.line }
                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: row.canOpen
                            cursorShape: Qt.PointingHandCursor
                            onClicked: page.host.go(row.modelData.step)
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: row.modelData.label + ": " + row.modelData.value
                    }
                }
            }
        }

        // What didn't take (the account is made, so it isn't a reason to stop)
        Column {
            id: notes
            visible: Welcome.notes.length > 0
            y: summary.y + summary.height + 10
            width: parent.width
            spacing: 3
            Repeater {
                model: Welcome.notes
                delegate: Text {
                    required property string modelData
                    width: notes.width
                    wrapMode: Text.Wrap
                    text: "· " + modelData
                    color: Look.tone.warn.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }

        // The board's tip
        Row {
            visible: !notes.visible
            y: summary.y + summary.height + 14
            width: parent.width
            spacing: 10
            PathIcon { size: 16; lineWidth: 2; path: "M9 18h6 M10 21h4 M12 3a6 6 0 0 0-3.5 10.9c.6.5 1 1.2 1 2.1h5c0-.9.4-1.6 1-2.1A6 6 0 0 0 12 3z"; color: page.k.acc }
            Text {
                width: parent.width - 26
                wrapMode: Text.Wrap
                text: qsTr("Tip: push the pointer into the top-left corner to see every window at once, and drag a window to a screen edge to snap it.")
                color: page.k.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"
        text: page.greeterState === "error" ? qsTr("The login screen lets you in with your new password.")
            : qsTr("Your account and settings are made when you start, not before.")
        Btn { text: qsTr("Back"); enabled: page.phase === "" && !page.busy; onClicked: page.host.back() }
        Btn {
            visible: page.greeterState === "error"
            text: qsTr("Go to the login screen")
            onClicked: Qt.exit(0)
        }
        Btn {
            visible: page.greeterState !== "error" && !(page.phase === "ready" && !Welcome.session)
            text: Welcome.error !== "" ? qsTr("Try again") : qsTr("Start using your computer")
            kind: "primary"
            pad: 26
            enabled: !page.busy
            onClicked: page.host.start()
        }
    }
}
