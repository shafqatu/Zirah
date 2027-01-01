import QtQuick
import Zirah.Ui
import Zirah.Welcome

// Step 3, Your account (new: the installer no longer asks): your name, the
// account name made from it, a picture (your initials on a colour, for now:
// Zirah has no set of pictures yet), the password twice. The first account
// is always an administrator. Beside it, the login screen as it will show
// you, in its own steel and gold.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var h: host || ({})
    readonly property bool show: h.attempted === true
    readonly property string initials: host ? host.initials(host.fullName) : ""
    readonly property color picture: host ? host.pictureColors[host.pictureColor] : "#2563EB"
    function strength(pw) {
        if (pw.length < 8) return pw.length === 0 ? 0 : 1
        let s = 1
        if (pw.length >= 12) s++
        if (pw.length >= 16) s++
        const kinds = [/[a-z]/, /[A-Z]/, /[0-9]/, /[^A-Za-z0-9]/].filter(r => r.test(pw)).length
        if (kinds >= 3) s++
        return Math.min(4, s)
    }
    readonly property int score: strength(h.password || "")

    component Label: Text { color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
    component Hint: Text {
        property bool bad: false
        width: parent ? parent.width : 0
        wrapMode: Text.Wrap
        color: bad ? Look.tone.bad.ink : page.k.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
    }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        StepHeader {
            id: header
            width: parent.width
            eyebrow: page.host ? page.host.stepText("account") : ""
            title: qsTr("Your account")
            sub: qsTr("The first account on this computer. You look after it: installing apps and changing settings for everyone.")
        }

        // ---- the login screen, showing you ----
        Column {
            id: left
            y: header.height + 16
            width: 236
            spacing: 12
            Rectangle {
                id: login
                width: parent.width; height: 292
                radius: Look.square ? 0 : 12
                readonly property bool one: Look.mono
                readonly property color silver: one ? Look.ink : "#F3F4F6"
                readonly property color silverMuted: one ? Look.ink : "#AEB4BE"
                readonly property color gold: one ? Look.ink : "#DDAE48"
                border.width: 1
                border.color: one ? Look.ink : Qt.rgba(1, 1, 1, Look.dk ? 0.14 : 0)
                gradient: Gradient {
                    GradientStop { position: 0; color: login.one ? Look.paper : "#2A2D33" }
                    GradientStop { position: 0.5; color: login.one ? Look.paper : "#17191D" }
                    GradientStop { position: 1; color: login.one ? Look.paper : "#0E0F12" }
                }
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("The login screen, with your name")
                // The gold light from above
                Rectangle {
                    visible: !login.one
                    x: parent.width * 0.2; y: 1; width: parent.width * 0.6; height: 1
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: "transparent" }
                        GradientStop { position: 0.5; color: Qt.rgba(251 / 255, 230 / 255, 160 / 255, 0.6) }
                        GradientStop { position: 1; color: "transparent" }
                    }
                }
                Text {
                    x: 14; y: 12
                    text: qsTr("LOGIN SCREEN")
                    color: login.silverMuted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold; font.letterSpacing: 1
                }
                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 40
                    spacing: 8
                    // The picture in its gold ring
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 104; height: 104; radius: 52
                        color: "transparent"
                        border.width: 3; border.color: login.gold
                        Rectangle {
                            anchors.centerIn: parent
                            width: 92; height: 92; radius: 46
                            color: login.one ? Look.ink : page.picture
                            Text {
                                anchors.centerIn: parent
                                text: page.initials || "?"
                                color: login.one ? Look.paper : "#FFFFFF"
                                font.family: "Inter"; font.pixelSize: page.initials.length > 1 ? 34 : 40; font.weight: Font.DemiBold
                            }
                        }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: login.width - 24
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        text: page.h.fullName && page.h.fullName.trim() !== "" ? page.h.fullName.trim() : qsTr("Your name")
                        opacity: page.h.fullName && page.h.fullName.trim() !== "" ? 1 : 0.5
                        color: login.silver
                        font.family: "Sora"; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                    }
                    Item { width: 1; height: 2 }
                    // The password field, gold-edged, with as many dots as typed
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: login.width - 40; height: 34
                        radius: Look.square ? 0 : 17
                        color: login.one ? Look.paper : Qt.rgba(1, 1, 1, 0.06)
                        border.width: 1; border.color: login.one ? Look.ink : Qt.rgba(221 / 255, 174 / 255, 72 / 255, 0.7)
                        Text {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            text: (page.h.password || "").length ? "●".repeat(Math.min(14, page.h.password.length)) : qsTr("Password")
                            color: (page.h.password || "").length ? login.silver : login.silverMuted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs((page.h.password || "").length ? 9 : 12.5); font.letterSpacing: 1.5
                        }
                        Rectangle {
                            anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                            width: 26; height: 26; radius: Look.square ? 0 : 13
                            gradient: Gradient {
                                GradientStop { position: 0; color: login.one ? Look.ink : "#FBE6A0" }
                                GradientStop { position: 1; color: login.one ? Look.ink : "#B98420" }
                            }
                            PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.4; path: "M5 12h14 M13 6l6 6-6 6"; color: login.one ? Look.paper : "#2A1C05" }
                        }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: page.h.userName ? qsTr("%1 · administrator").arg(page.h.userName) : qsTr("administrator")
                        color: login.silverMuted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
            // The picture's colour
            Column {
                width: parent.width
                spacing: 7
                Label { text: qsTr("Your picture’s colour") }
                Row {
                    spacing: 8
                    Repeater {
                        model: page.host ? page.host.pictureColors : []
                        delegate: Rectangle {
                            id: swatch
                            required property string modelData
                            required property int index
                            readonly property bool on: page.host.pictureColor === index
                            width: 28; height: 28; radius: 14
                            color: "transparent"
                            border.width: 2; border.color: on ? page.k.text : "transparent"
                            Rectangle { anchors.centerIn: parent; width: 20; height: 20; radius: 10; color: parent.modelData
                                        border.width: Look.mono ? 1 : 0; border.color: Look.ink }
                            MouseArea { id: swatchMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.host.pictureColor = parent.index }
                            // Its name (Main.qml's pictureColors, in order)
                            HoverTip { target: swatch; hovered: swatchMouse.containsMouse; text: [qsTr("Blue"), qsTr("Violet"), qsTr("Pink"), qsTr("Coral"), qsTr("Green"), qsTr("Teal")][swatch.index] || qsTr("Colour %1").arg(swatch.index + 1) }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: qsTr("Colour %1").arg(index + 1)
                            Accessible.checked: on
                        }
                    }
                }
                Hint { text: qsTr("A photo can come later, in Control Panel › Users.") }
            }
        }

        // ---- your name, the account name, the password ----
        Column {
            x: left.width + 24
            y: header.height + 16
            width: parent.width - x
            spacing: 6

            Label { text: qsTr("Your name") }
            Field {
                width: parent.width; height: 34
                placeholder: qsTr("Sam Lee")
                name: qsTr("Your name")
                warn: page.show && page.h.nameProblem !== ""
                text: page.h.fullName || ""
                onEdited: page.host.fullName = text
                Component.onCompleted: if (page.h.step === "account" && (page.h.fullName || "") === "") input.forceActiveFocus()
            }
            Hint { visible: page.show && page.h.nameProblem !== ""; bad: true; text: page.h.nameProblem || "" }
            Item { width: 1; height: 6 }

            Label { text: qsTr("Account name") }
            Field {
                width: parent.width; height: 34
                // In JetBrains Mono whatever the theme (Unix Classic's 3270 is small for a name)
                input.font.family: Look.k.mono
                input.font.pixelSize: Theme.fs(13)
                name: qsTr("Account name")
                warn: page.h.userName !== "" && page.h.userProblem !== "" || page.show && page.h.userProblem !== ""
                text: page.h.userName || ""
                onEdited: { page.host.userNameTyped = text !== ""; page.host.userName = text.toLowerCase() }
            }
            Hint {
                bad: (page.h.userName !== "" || page.show) && page.h.userProblem !== ""
                text: bad ? page.h.userProblem : qsTr("Your folder is /home/%1. The account name can’t be changed later.").arg(page.h.userName || "…")
            }
            Item { width: 1; height: 6 }

            Row {
                width: parent.width
                spacing: 12
                readonly property real half: (width - 12) / 2
                Column {
                    width: parent.half
                    spacing: 6
                    Label { text: qsTr("Password") }
                    Field {
                        width: parent.width; height: 34
                        name: qsTr("Password")
                        input.echoMode: TextInput.Password
                        input.passwordCharacter: "•"
                        warn: page.show && (page.h.password || "").length < 8
                        text: page.h.password || ""
                        onEdited: page.host.password = text
                    }
                    // How strong: four bars
                    Row {
                        width: parent.width
                        spacing: 4
                        Repeater {
                            model: 4
                            delegate: Rectangle {
                                required property int index
                                width: (parent.width - 12 - 64) / 4; height: 5
                                anchors.verticalCenter: parent.verticalCenter
                                radius: Look.square ? 0 : 2.5
                                color: index < page.score ? [Look.tone.bad.fill, Look.tone.warn.fill, Look.tone.ok.fill, Look.tone.ok.fill][page.score - 1] : page.k.track
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            }
                        }
                        Text {
                            width: 64
                            horizontalAlignment: Text.AlignRight
                            text: [qsTr("Empty"), qsTr("Too short"), qsTr("Fair"), qsTr("Good"), qsTr("Strong")][page.score]
                            color: page.score === 1 ? Look.tone.bad.ink : page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium
                        }
                    }
                }
                Column {
                    width: parent.half
                    spacing: 6
                    Label { text: qsTr("Password again") }
                    Field {
                        width: parent.width; height: 34
                        name: qsTr("Password again")
                        input.echoMode: TextInput.Password
                        input.passwordCharacter: "•"
                        warn: (page.h.password2 || "") !== "" && page.h.password2 !== page.h.password
                        text: page.h.password2 || ""
                        onEdited: page.host.password2 = text
                    }
                    Row {
                        spacing: 5
                        readonly property bool same: (page.h.password2 || "") !== "" && page.h.password2 === page.h.password
                        readonly property bool differ: (page.h.password2 || "") !== "" && page.h.password2 !== page.h.password
                        PathIcon {
                            visible: parent.same || parent.differ
                            anchors.verticalCenter: parent.verticalCenter
                            size: 13; lineWidth: 2.6
                            path: parent.same ? "M5 12.5l4.5 4.5L19 7.5" : "M6 6l12 12 M18 6L6 18"
                            color: parent.same ? Look.tone.ok.ink : Look.tone.bad.ink
                        }
                        Text {
                            text: parent.same ? qsTr("The same") : parent.differ ? qsTr("Not the same yet") : qsTr("To be sure it’s right")
                            color: parent.same ? Look.tone.ok.ink : parent.differ ? Look.tone.bad.ink : page.k.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
            }
            Hint {
                bad: page.show && page.h.passwordProblem !== ""
                text: bad ? page.h.passwordProblem
                          : qsTr("At least 8 characters. Typed on the %1 keyboard; you’ll type it to log in, and when a change needs an administrator.")
                                .arg(page.host ? page.host.keyboard.toUpperCase() : "")
            }
            Item { width: 1; height: 10 }
            Rectangle { width: parent.width; height: 1; color: page.k.line }
            Item { width: 1; height: 6 }
            Check {
                width: parent.width
                checked: true
                enabled: false
                text: qsTr("This person is an administrator")
                sub: qsTr("The first account always is. Accounts you add later can be everyday ones.")
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"
        text: qsTr("Your password stays on this computer. It also opens your saved passwords.")
        Btn { text: qsTr("Back"); onClicked: page.host.back() }
        Btn { text: qsTr("Continue"); kind: "primary"; pad: 26; onClicked: page.host.next() }
    }
}
