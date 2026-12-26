import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "LendWords.js" as W

// Control Panel › Users (the canvas board "Users, Power & Battery, Keyboard &
// Mouse"): your card first (your picture in a ring, your account, and the
// login screen as it shows you), logging in by itself, then everyone else as
// cards, each Standard or Administrator. Changing anyone else's account asks
// for an administrator's password (zirah-users-helper).
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#A855F7"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var me: Accounts.me
    readonly property var others: Accounts.people.filter((p) => !p.me)
    property string dialog: ""          // add | password | remove | picture
    property var removing: ({})
    property string message: ""

    Connections {
        target: Accounts
        function onDone(what, ok, why) {
            if (!ok) return
            page.dialog = ""
            page.message = what === "add" ? qsTr("Added. They can log in on the login screen now.")
                         : what === "password" ? qsTr("Your password changed. Use it next time you log in or unlock.")
                         : what === "remove" ? qsTr("Removed.") : ""
        }
    }

    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: page.c.divider }
    // A small status label: strong (the accent), ok, warn, or plain
    component Pill: Rectangle {
        id: pill
        property string text
        property bool strong: false
        property string tone: ""
        readonly property color ink: page.c.mono ? page.c.text : strong ? page.c.accent : tone === "ok" ? page.c.ok : tone === "warn" ? page.c.warn : page.c.muted
        // Its words' ink, from the top of their line: Urdu's Nastaliq reaches above the line, so the
        // pill is as tall as the ink and the ink goes in its middle (never over the line above)
        TextMetrics { id: inkMetrics; font: pillText.font; text: pill.text }
        readonly property rect inkBox: inkMetrics.tightBoundingRect
        readonly property real inkTop: pillText.baselineOffset + inkBox.y
        readonly property bool spills: inkTop < 0 || inkTop + inkBox.height > pillText.implicitHeight
        width: pillText.implicitWidth + 16
        height: spills ? Math.max(20, Math.ceil(inkBox.height) + 8) : Math.max(20, pillText.implicitHeight + 2)
        radius: page.c.square ? 0 : Math.min(10, height / 2)
        color: page.c.mono ? page.c.bg : strong || tone !== "" ? Paint.alpha(ink, page.t.dark ? 0.22 : 0.12) : Paint.alpha(page.c.text, 0.06)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Text { id: pillText; x: 8; y: pill.spills ? Math.round((pill.height - pill.inkBox.height) / 2 - pill.inkTop) : Math.round((pill.height - implicitHeight) / 2)
               text: pill.text; color: page.c.mono ? page.c.text : pill.strong || pill.tone !== "" ? pill.ink : page.c.muted
               font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
    }
    component LinkText: Text {
        id: lt
        property bool danger: false
        signal clicked()
        color: danger ? page.c.bad : page.c.accent
        // Never wider than what holds it: long words wrap instead of running past the card's edge
        width: Math.min(implicitWidth, parent ? parent.width : implicitWidth); wrapMode: Text.Wrap
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
        font.underline: page.c.mono || ltMouse.containsMouse
        Accessible.role: Accessible.Button
        Accessible.name: text
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }
    // A round picture, or the first letter of the name on a soft colour
    component Face: Rectangle {
        id: face
        property var person: ({})
        property int size: 38
        readonly property color hue: ["#2563EB", "#0D9488", "#9333EA", "#DB2777", "#EA580C", "#16A34A"][Math.abs((person.uid || 0) % 6)]
        width: size; height: size
        radius: page.c.square && !person.picture ? 0 : size / 2
        color: person.picture ? "transparent" : page.c.mono ? "#FFFFFF" : Qt.alpha(hue, 0.16)
        border.width: page.c.mono && !person.picture ? 1 : 0; border.color: page.c.text
        Text { visible: !face.person.picture; anchors.centerIn: parent; text: face.person.initial || "?"
               color: page.c.mono ? page.c.text : face.hue; font.family: page.t.font; font.pixelSize: face.size * 0.42; font.weight: Font.DemiBold }
        Image { visible: !!face.person.picture; anchors.fill: parent; source: face.person.picture || ""; sourceSize: Qt.size(face.size * 2, face.size * 2); smooth: true; cache: false }
    }
    component ChoiceGroup: Column {
        id: cg
        property string title
        property var options: []
        property var current
        signal picked(var value)
        width: parent ? parent.width : 0
        spacing: 8
        Accessible.role: Accessible.Grouping
        Accessible.name: title
        Text { text: cg.title; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        Repeater {
            model: cg.options
            delegate: Item {
                id: opt
                required property var modelData
                readonly property bool on: cg.current === modelData.value
                width: cg.width; height: optCol.implicitHeight
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checked: on
                Rectangle {
                    y: 1
                    width: 16; height: 16; radius: page.c.square ? 0 : 8
                    color: "transparent"; border.width: 1.5; border.color: opt.on ? page.t.accent : page.t.muted
                    Rectangle { anchors.centerIn: parent; visible: opt.on; width: 8; height: 8; radius: page.c.square ? 0 : 4; color: page.t.accent }
                }
                Column {
                    id: optCol
                    x: 26; width: parent.width - 26
                    spacing: 1
                    Text { width: parent.width; text: opt.modelData.label; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: opt.on ? Font.DemiBold : Font.Normal }
                    Text { visible: !!opt.modelData.hint; width: parent.width; wrapMode: Text.Wrap; text: opt.modelData.hint || ""
                           color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                MouseArea { anchors.fill: parent; onClicked: cg.picked(opt.modelData.value) }
            }
        }
    }
    // The login screen, as it shows you (beside your buttons, or under them when they need the room)
    component LoginShot: Column {
        width: 196
        spacing: 6
        Rectangle {
            width: parent.width; height: 126
            radius: page.c.square ? 0 : 8
            color: page.c.mono ? page.c.text : "#1E293B"
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("The login screen")
            Item {
                anchors.fill: parent; anchors.margins: page.c.mono ? 2 : 3
                clip: true
                Wallpaper { anchors.fill: parent }
                Rectangle { anchors.fill: parent; color: Paint.alpha("#000000", page.c.mono ? 0 : 0.18) }
                Text { anchors.horizontalCenter: parent.horizontalCenter; y: 6; text: Qt.formatTime(new Date(), "hh:mm"); color: "#FFFFFF"
                       style: page.c.mono ? Text.Outline : Text.Raised; styleColor: page.c.mono ? "#000000" : Paint.alpha("#000000", 0.3)
                       font.family: page.t.font; font.pixelSize: 15; font.weight: Font.DemiBold }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 30
                    width: 104; height: 82
                    radius: page.c.square ? 0 : 7
                    color: page.c.mono ? "#FFFFFF" : Paint.alpha(page.t.dark ? "#18181B" : "#FFFFFF", 0.86)
                    border.width: 1; border.color: page.c.mono ? "#000000" : Paint.alpha("#FFFFFF", 0.5)
                    Column {
                        anchors.centerIn: parent
                        spacing: 4
                        Face { anchors.horizontalCenter: parent.horizontalCenter; person: page.me; size: 26 }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; width: 92; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                               text: page.me.fullName || page.me.name || qsTr("You"); color: page.c.mono ? "#000000" : page.t.dark ? "#FFFFFF" : "#0F172A"
                               font.family: page.t.font; font.pixelSize: 11; font.weight: Font.DemiBold }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 76; height: 14; radius: page.c.square ? 0 : 3
                            readonly property bool auto: Accounts.autoLogin !== "" && Accounts.autoLogin === page.me.name
                            color: auto ? "transparent" : page.c.mono ? "#FFFFFF" : page.t.dark ? Paint.alpha("#FFFFFF", 0.1) : "#F1F5F9"
                            border.width: auto ? 0 : 1; border.color: page.c.mono ? "#000000" : Paint.alpha(page.t.dark ? "#FFFFFF" : "#0F172A", 0.15)
                            Text { anchors.centerIn: parent; text: parent.auto ? qsTr("Logging in…") : "• • • • • •"
                                   color: page.c.mono ? "#000000" : page.t.dark ? "#E4E4E7" : "#475569"; font.family: page.t.font; font.pixelSize: parent.auto ? 8 : 7 }
                        }
                    }
                }
            }
        }
        Text { width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter; text: qsTr("On the login screen"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
    }
    component Meter: Row {
        id: meter
        property var result: ({ score: 0, words: "" })
        property bool shown: true
        spacing: 8
        visible: shown
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 120; height: 4; radius: page.c.square ? 0 : 2
            color: Qt.alpha(page.t.text, 0.15)
            Rectangle { height: 4; radius: parent.radius; width: parent.width * Math.max(0.08, meter.result.score / 4)
                        color: page.c.mono ? page.t.text : meter.result.score >= 3 ? page.c.ok : meter.result.score === 2 ? page.c.warn : page.c.bad }
        }
        Text { text: meter.result.words; color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
    }
    component DialogCard: Item {
        id: dlg
        property string name
        property string title
        property int cardWidth: 480
        default property alias content: dCol.data
        parent: page.host ? page.host.contentItem : page
        anchors.fill: parent
        z: 120
        visible: page.dialog === name
        Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal
        Glass {
            id: dCard
            kind: "menu"
            anchors.centerIn: parent
            width: dlg.cardWidth
            height: dCol.implicitHeight + 44
            Keys.onEscapePressed: if (!Accounts.busy) page.dialog = ""
            Accessible.role: Accessible.Dialog
            Accessible.name: dlg.title
            Column {
                id: dCol
                x: 24; y: 22
                width: parent.width - 48
                spacing: 14
                Text { width: parent.width; wrapMode: Text.Wrap; text: dlg.title; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
            }
        }
        function focusCard() { dCard.forceActiveFocus() }
    }

    Text {
        visible: page.message !== "" || Accounts.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: Accounts.error !== "" && page.dialog === "" ? Accounts.error : page.message
        color: Accounts.error !== "" && page.dialog === "" ? page.c.bad : page.c.ok
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }

    // ---- You: your card, and how the login screen shows you ----
    PageHero {
        width: parent.width
        hue: page.hueColor
        padding: 18
        Column {
            width: parent.width
            spacing: 14
            Row {
                id: heroRow
                width: parent.width
                spacing: 20
                // The login screen beside your buttons only while both buttons fit; nothing is ever drawn over them
                readonly property bool roomy: width - 104 - loginShot.width - 40 >= pictureButton.implicitWidth + 8 + passwordButton.implicitWidth
                // Your picture, in a ring, with a button to change it
                Item {
                    width: 104; height: 104
                    anchors.verticalCenter: parent.verticalCenter
                    Rectangle {
                        anchors.fill: parent
                        radius: page.c.square ? 0 : width / 2
                        color: "transparent"
                        border.width: 3; border.color: page.c.mono ? page.c.text : page.hue.mid
                    }
                    Face { anchors.centerIn: parent; person: page.me; size: 90 }
                    Rectangle {
                        id: pictureBadge
                        x: parent.width - width + 2; y: parent.height - height + 2
                        width: 32; height: 32; radius: page.c.square ? 0 : 16
                        color: page.c.mono ? page.c.bg : page.t.dark ? "#26262A" : "#FFFFFF"
                        border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; color: page.c.text; path: "M4 8h3l2-2.5h6L17 8h3v11H4z M12 10.5a3 3 0 1 0 0 6a3 3 0 1 0 0-6z" }
                        MouseArea { id: pictureBadgeMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { page.message = ""; Accounts.clearError(); page.dialog = "picture" } }
                        HoverTip { target: pictureBadge; hovered: pictureBadgeMouse.containsMouse; text: qsTr("Change your picture") }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Change your picture")
                    }
                }
                Column {
                    width: parent.width - 104 - (heroRow.roomy ? loginShot.width + 40 : 20)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Text { text: qsTr("YOU"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text { width: parent.width; elide: Text.ElideRight; text: page.me.fullName || page.me.name || qsTr("You"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold }
                    Text { visible: !!page.me.name; width: parent.width; elide: Text.ElideRight; text: (page.me.name || "") + " · /home/" + (page.me.name || ""); color: page.c.muted; font.family: page.t.monoFont; font.pixelSize: Theme.fs(12) }
                    Flow {
                        width: parent.width
                        spacing: 6
                        Pill { text: page.me.admin ? qsTr("Administrator") : qsTr("Standard"); strong: page.me.admin === true }
                        Pill { visible: Accounts.autoLogin !== "" && Accounts.autoLogin === page.me.name; text: qsTr("Logs in by itself"); tone: "warn" }
                    }
                    Flow {
                        width: parent.width
                        topPadding: 4
                        spacing: 8
                        PushButton { id: pictureButton; fontSize: 12; text: qsTr("Change picture…")
                                     onClicked: { page.message = ""; Accounts.clearError(); page.dialog = "picture" } }
                        PushButton { id: passwordButton; fontSize: 12; text: qsTr("Change password…")
                                     onClicked: { page.message = ""; Accounts.clearError(); page.dialog = "password" } }
                    }
                }
                LoginShot { id: loginShot; visible: heroRow.roomy; anchors.verticalCenter: parent.verticalCenter }
            }
            // Too narrow for all three (a long language, Larger text, a narrow window): the login screen goes under
            Item {
                visible: !heroRow.roomy
                width: parent.width; height: shotBelow.height
                LoginShot { id: shotBelow; anchors.left: parent.left; anchors.leftMargin: 124 }
            }
        }
    }

    // ---- Your fingers (fingerprint login; only with a reader Zirah can use) ----
    FingersCard { width: parent.width; host: page.host }

    // ---- Logging in by itself ----
    Card {
        width: parent.width
        Item {
            width: parent.width
            height: autoCol.implicitHeight + 28
            Rectangle {
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 36; height: 36; radius: page.c.square ? 0 : 9
                color: page.c.mono ? page.c.bg : page.hue.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2; color: page.hue.ink; path: "M10 17l5-5-5-5 M15 12H3 M14 4h5a1 1 0 0 1 1 1v14a1 1 0 0 1-1 1h-5" }
            }
            Column {
                id: autoCol
                x: 64; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 64 - autoSwitch.width - 32
                spacing: 2
                Text { text: qsTr("Log in by itself"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Text { width: parent.width; wrapMode: Text.Wrap
                       text: Security.level === "strict" ? qsTr("Strict keeps this off. Anyone who turned on this computer would get your desktop.")
                                                         : qsTr("Anyone who turns on this computer gets your desktop. Your passwords and keys stay locked until you type your password. Strict keeps this off.")
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            Toggle {
                id: autoSwitch
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Log in by itself")
                checked: Accounts.autoLogin !== "" && Accounts.autoLogin === page.me.name
                enabled: !Accounts.busy && (Security.level !== "strict" || checked)
                onToggled: (on) => { page.message = ""; Accounts.setAutoLogin(on) }
            }
        }
    }

    // ---- Everyone else ----
    Card {
        width: parent.width
        padding: 16
        spacing: 12
        Flow {
            width: parent.width
            spacing: 10
            Text { id: othersTitle; text: qsTr("Other people"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                   Accessible.role: Accessible.Heading; Accessible.name: text }
            Text {
                id: othersCount
                // On the heading's baseline (a Flow can't anchor it)
                topPadding: Math.max(0, othersTitle.baselineOffset - countMetrics.ascent)
                FontMetrics { id: countMetrics; font: othersCount.font }
                width: Math.min(implicitWidth, parent.width); wrapMode: Text.Wrap
                text: (page.others.length === 0 ? qsTr("Only you have an account here") : page.others.length === 1 ? qsTr("1 more person") : qsTr("%1 more people").arg(page.others.length))
                      + " · " + (Accounts.administrators() === 1 ? qsTr("1 administrator") : qsTr("%1 administrators").arg(Accounts.administrators()))
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Flow {
            id: peopleFlow
            width: parent.width
            spacing: 10
            // Two side by side while each has room for its words; one per row when not
            readonly property real tileWidth: width >= Theme.fs(560) ? (width - 10) / 2 : width
            Repeater {
                model: page.others
                delegate: Rectangle {
                    id: other
                    required property var modelData
                    required property int index
                    readonly property bool lastAdmin: modelData.admin && Accounts.administrators() <= 1
                    width: peopleFlow.tileWidth; height: Math.max(92, info.y + info.height + 8 + acts.height + 12)
                    radius: page.c.itemRadius
                    color: page.c.mono ? page.c.bg : page.c.card
                    border.width: 1; border.color: page.c.cardBorder
                    Face { x: 14; y: 14; person: other.modelData; size: 44 }
                    Column {
                        id: info
                        x: 70; y: 13
                        width: parent.width - 70 - 12
                        spacing: 3
                        Text { width: parent.width; elide: Text.ElideRight; text: other.modelData.fullName; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                        Flow {
                            width: parent.width
                            spacing: 6
                            Pill { text: other.modelData.admin ? qsTr("Administrator") : qsTr("Standard"); strong: other.modelData.admin === true }
                            Pill { visible: other.modelData.loggedIn === true; text: qsTr("logged in now"); tone: "ok" }
                        }
                    }
                    Flow {
                        id: acts
                        x: 70; y: parent.height - height - 12
                        width: parent.width - 70 - 12
                        spacing: 16
                        LinkText { visible: !other.lastAdmin && !Accounts.busy; text: other.modelData.admin ? qsTr("Make standard") : qsTr("Make administrator")
                                   onClicked: { page.message = ""; Accounts.setAdmin(other.modelData.name, !other.modelData.admin) } }
                        LinkText { visible: !other.lastAdmin && !Accounts.busy; danger: true; text: qsTr("Remove…")
                                   onClicked: { page.message = ""; Accounts.clearError(); page.removing = other.modelData; page.dialog = "remove" } }
                        Text { visible: other.lastAdmin; width: Math.min(implicitWidth, acts.width); wrapMode: Text.Wrap; text: qsTr("The only administrator"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
            // Add someone
            Rectangle {
                width: peopleFlow.tileWidth; height: Math.max(92, addRow.implicitHeight + 24)
                radius: page.c.itemRadius
                color: addMouse.containsMouse && !Accounts.busy ? (page.c.mono ? page.c.hover : Paint.alpha(page.c.accent, 0.05)) : "transparent"
                border.width: 1.5; border.color: page.c.divider
                opacity: Accounts.busy ? 0.5 : 1
                Row {
                    id: addRow
                    anchors.centerIn: parent
                    spacing: 12
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 44; height: 44; radius: page.c.square ? 0 : 22
                        color: page.c.mono ? page.c.bg : page.hue.soft
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2.2; color: page.hue.ink; path: "M12 5v14 M5 12h14" }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, peopleFlow.tileWidth - 44 - 12 - 24); wrapMode: Text.Wrap; text: qsTr("Add a person…"); color: page.c.mono ? page.c.text : page.c.accent; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                }
                MouseArea { id: addMouse; anchors.fill: parent; hoverEnabled: true; enabled: !Accounts.busy; cursorShape: Qt.PointingHandCursor
                            onClicked: { page.message = ""; Accounts.clearError(); page.dialog = "add" } }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Add a person…")
            }
        }
        Text { width: parent.width; wrapMode: Text.Wrap
               text: qsTr("Adding, removing and changing other people’s accounts asks for an administrator’s password.")
               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
    }

    // ---- Lending this computer (src/lend): yours only, as Security Center's card ----
    Card {
        id: lendCard
        visible: !Lend.borrower
        width: parent.width
        readonly property var brass: Paint.hue(W.brass, page.t, page.c)
        readonly property var last: Lend.history.length > 0 ? Lend.history[0] : null
        readonly property bool now: Lend.active
        Component.onCompleted: Lend.refreshHistory()
        Item {
            id: lendBox
            width: parent.width
            // The button beside the words while they keep room to read; under them when not
            readonly property bool side: width - 64 - lendRight.width - 32 >= Theme.fs(220)
            height: side ? Math.max(lendCol.implicitHeight, lendRight.height) + 28 : lendCol.implicitHeight + 12 + lendRight.height + 28
            Rectangle {
                x: 16; y: lendBox.side ? (parent.height - height) / 2 : 14
                width: 36; height: 36; radius: page.c.square ? 0 : 9
                color: page.c.mono ? page.c.bg : lendCard.brass.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2.1; color: lendCard.brass.ink; path: W.icons.key }
            }
            Column {
                id: lendCol
                x: 64; y: lendBox.side ? (parent.height - implicitHeight) / 2 : 14
                width: lendBox.side ? parent.width - 64 - lendRight.width - 32 : parent.width - 64 - 16
                spacing: 2
                Text { text: qsTr("Lending"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                Text {
                    id: lendLine
                    width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: lendCard.now ? qsTr("Lent to %1 now").arg(Lend.name)
                        : lendCard.last ? qsTr("Last lent to %1").arg(lendCard.last.name || "") + " · " + W.line(lendCard.last)
                        : qsTr("Lend this computer to someone for a while, walled off from your things")
                    color: lendCard.now ? lendCard.brass.ink : page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: lendCard.now ? Font.DemiBold : Font.Normal
                }
                LinkText {
                    visible: !!lendCard.last || lendCard.now
                    text: qsTranslate("controlpanel", "Every time this computer was lent")
                    onClicked: page.host.open("security/lending")
                }
            }
            Row {
                id: lendRight
                x: lendBox.side ? parent.width - width - 16 : 64
                y: lendBox.side ? (parent.height - height) / 2 : lendCol.y + lendCol.implicitHeight + 12
                spacing: 14
                // The last lending, as a lane: when in the day it was lent
                LendingLane {
                    visible: !lendCard.now && !!lendCard.last && parts.length > 0 && page.width > 620
                    anchors.verticalCenter: parent.verticalCenter
                    width: 94
                    head: lendCard.last || ({})
                }
                PushButton {
                    id: lendButton
                    visible: !lendCard.now
                    anchors.verticalCenter: parent.verticalCenter
                    fontSize: 12
                    text: qsTr("Lend this computer…")
                    onClicked: {
                        // The shell's own card, over this window (src/shell)
                        const why = ControlPanel.openAppWith("zirah-shell", ["--lend"], "zirah-shell")
                        if (why !== "" && page.host) page.host.toast(qsTr("The desktop didn’t answer. Try again in a moment."))
                    }
                }
            }
        }
    }
    // Search's "Lend this computer" (Items.js: users/lend) comes here
    onHostChanged: if (host && host.subPage === "lend") lendLater.start()
    Connections {
        target: page.host
        ignoreUnknownSignals: true
        function onSubPageChanged() { if (page.host.subPage === "lend") lendLater.start() }
    }
    Timer { id: lendLater; interval: 150; onTriggered: if (lendCard.visible) page.host.scrollToItem(lendCard) }

    // ---- Everyone's fingers, for administrators ----
    FingerAdminCard { width: parent.width }

    // ================= Add a person =================
    DialogCard {
        id: addDialog
        name: "add"
        title: qsTr("Add a person")
        cardWidth: 500
        property bool admin: false
        property bool nameTouched: false
        readonly property string nameWhy: Accounts.checkName(addName.text)
        readonly property var strength: Accounts.strength(addPw.text)
        readonly property bool ready: addFull.text.trim() !== "" && nameWhy === "" && addPw.text.length >= 8 && addPw.text === addPw2.text && !Accounts.busy
        onVisibleChanged: if (visible) { addFull.text = ""; addName.text = ""; addPw.text = ""; addPw2.text = ""; admin = false; nameTouched = false
                                         Qt.callLater(() => addFull.input.forceActiveFocus()) }
        Column {
            width: parent.width; spacing: 5
            Text { text: qsTr("Full name"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Field { id: addFull; width: parent.width; name: qsTr("Full name")
                    onEdited: if (!addDialog.nameTouched) addName.text = Accounts.suggestName(text)
                    onAccepted: addName.input.forceActiveFocus() }
            Text { text: qsTr("Shown on the login screen"); color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Column {
            width: parent.width; spacing: 5
            Text { text: qsTr("Account name"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Field { id: addName; width: parent.width; mono: true; name: qsTr("Account name"); warn: addName.text !== "" && addDialog.nameWhy !== ""
                    onEdited: addDialog.nameTouched = true; onAccepted: addPw.input.forceActiveFocus() }
            Text { width: parent.width; wrapMode: Text.Wrap
                   text: addName.text !== "" && addDialog.nameWhy !== "" ? addDialog.nameWhy : qsTr("Their home folder is /home/%1. It can’t be changed later.").arg(addName.text || qsTr("name"))
                   color: addName.text !== "" && addDialog.nameWhy !== "" ? page.c.bad : page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        ChoiceGroup {
            title: qsTr("Account type")
            options: [{ label: qsTr("Standard"), hint: qsTr("Uses apps and changes their own settings. Asks an administrator for the rest."), value: false },
                      { label: qsTr("Administrator"), hint: qsTr("Also installs software and changes other people’s accounts and the whole computer’s settings."), value: true }]
            current: addDialog.admin
            onPicked: (v) => addDialog.admin = v
        }
        Column {
            width: parent.width; spacing: 5
            Text { text: qsTr("Password"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Row {
                width: parent.width; spacing: 8
                Field { id: addPw; width: (parent.width - 8) / 2; name: qsTr("Password"); input.echoMode: TextInput.Password; onAccepted: addPw2.input.forceActiveFocus() }
                Field { id: addPw2; width: (parent.width - 8) / 2; name: qsTr("Type it again"); placeholder: qsTr("Type it again"); input.echoMode: TextInput.Password
                        warn: addPw2.text !== "" && addPw2.text !== addPw.text
                        onAccepted: if (addDialog.ready) Accounts.add(addFull.text, addName.text, addDialog.admin, addPw.text) }
            }
            Meter { shown: addPw.text !== ""; result: addDialog.strength }
            Text { width: parent.width; wrapMode: Text.Wrap
                   text: addPw2.text !== "" && addPw2.text !== addPw.text ? qsTr("The two don’t match.") : qsTr("At least 8 characters. Tell them in person; they can change it once they’re in.")
                   color: addPw2.text !== "" && addPw2.text !== addPw.text ? page.c.bad : page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Text { visible: Accounts.error !== ""; width: parent.width; wrapMode: Text.Wrap; text: Accounts.error; color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        Item {
            width: parent.width; height: addOk.height
            Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - addOk.width - addCancel.width - 24; wrapMode: Text.Wrap
                   text: qsTr("Asks for an administrator’s password next"); color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            PushButton { id: addCancel; anchors.right: addOk.left; anchors.rightMargin: 8; text: qsTr("Cancel"); enabled: !Accounts.busy; onClicked: page.dialog = "" }
            PushButton { id: addOk; anchors.right: parent.right; primary: true; enabled: addDialog.ready
                         text: addFull.text.trim() ? qsTr("Add %1").arg(addFull.text.trim().split(" ")[0]) : qsTr("Add")
                         onClicked: Accounts.add(addFull.text, addName.text, addDialog.admin, addPw.text) }
        }
    }

    // ================= Change your password =================
    DialogCard {
        id: pwDialog
        name: "password"
        title: qsTr("Change your password")
        cardWidth: 460
        readonly property var strength: Accounts.strength(pwNew.text)
        readonly property bool ready: pwOld.text !== "" && pwNew.text.length >= 8 && pwNew.text === pwNew2.text && !Accounts.busy
        onVisibleChanged: if (visible) { pwOld.text = ""; pwNew.text = ""; pwNew2.text = ""; Qt.callLater(() => pwOld.input.forceActiveFocus()) }
        Column {
            width: parent.width; spacing: 5
            Text { text: qsTr("Current password"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Field { id: pwOld; width: parent.width; name: qsTr("Current password"); input.echoMode: TextInput.Password; onAccepted: pwNew.input.forceActiveFocus() }
        }
        Column {
            width: parent.width; spacing: 5
            Text { text: qsTr("New password"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Field { id: pwNew; width: parent.width; name: qsTr("New password"); input.echoMode: TextInput.Password; onAccepted: pwNew2.input.forceActiveFocus() }
        }
        Column {
            width: parent.width; spacing: 5
            Text { text: qsTr("Type it again"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Field { id: pwNew2; width: parent.width; name: qsTr("Type the new password again"); input.echoMode: TextInput.Password
                    warn: pwNew2.text !== "" && pwNew2.text !== pwNew.text
                    onAccepted: if (pwDialog.ready) Accounts.changePassword(pwOld.text, pwNew.text) }
        }
        Meter { shown: pwNew.text !== ""; result: pwDialog.strength }
        Rectangle {
            width: parent.width; height: pwInfo.implicitHeight + 18
            radius: page.c.square ? 0 : 8
            color: "transparent"; border.width: 1; border.color: Qt.alpha(page.t.text, 0.15)
            Text { id: pwInfo; x: 12; y: 9; width: parent.width - 24; wrapMode: Text.Wrap; lineHeight: 1.15
                   text: qsTr("Your passwords and keys (the login keyring) move to the new password too, so nothing is lost. Use it next time you log in or unlock.")
                   color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        }
        Text { visible: Accounts.error !== ""; width: parent.width; wrapMode: Text.Wrap; text: Accounts.error; color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        Row {
            anchors.right: parent.right
            spacing: 8
            PushButton { text: qsTr("Cancel"); enabled: !Accounts.busy; onClicked: page.dialog = "" }
            PushButton { primary: true; enabled: pwDialog.ready; text: Accounts.busy ? qsTr("Changing…") : qsTr("Change password")
                         onClicked: Accounts.changePassword(pwOld.text, pwNew.text) }
        }
    }

    // ================= Remove a person =================
    DialogCard {
        id: removeDialog
        name: "remove"
        title: qsTr("Remove %1’s account?").arg(page.removing.fullName || "")
        cardWidth: 480
        property bool keep: true
        onVisibleChanged: if (visible) keep = true
        Text { width: parent.width; wrapMode: Text.Wrap
               text: page.removing.loggedIn ? qsTr("%1 can’t log in any more. %1 is logged in now: that ends first, and anything unsaved is lost.").arg(page.removing.fullName || "")
                                            : qsTr("%1 can’t log in any more.").arg(page.removing.fullName || "")
               color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
        ChoiceGroup {
            title: qsTr("%1’s files").arg(page.removing.fullName || "")
            options: [{ label: qsTr("Keep them"), hint: qsTr("Closed to everyone else. Adding %1 again later gives them back.").arg(page.removing.name || ""), value: true },
                      { label: qsTr("Delete them"), hint: qsTr("Documents, pictures, settings and their keyring. This can’t be undone."), value: false }]
            current: removeDialog.keep
            onPicked: (v) => removeDialog.keep = v
        }
        Text { visible: Accounts.error !== ""; width: parent.width; wrapMode: Text.Wrap; text: Accounts.error; color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        Item {
            width: parent.width; height: rmOk.height
            Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - rmOk.width - rmCancel.width - 24; wrapMode: Text.Wrap
                   text: qsTr("Asks for an administrator’s password next"); color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            PushButton { id: rmCancel; anchors.right: rmOk.left; anchors.rightMargin: 8; text: qsTr("Cancel"); enabled: !Accounts.busy; onClicked: page.dialog = "" }
            PushButton { id: rmOk; anchors.right: parent.right; danger: true; enabled: !Accounts.busy; text: qsTr("Remove account")
                         onClicked: Accounts.remove(page.removing.name, removeDialog.keep) }
        }
    }

    // ================= Your picture =================
    DialogCard {
        id: picDialog
        name: "picture"
        title: qsTr("Your picture")
        cardWidth: 560
        property var pictures: []
        onVisibleChanged: if (visible) pictures = ControlPanel.pictures()
        Text { width: parent.width; wrapMode: Text.Wrap
               text: picDialog.pictures.length ? qsTr("From your Pictures, Downloads and Desktop. It’s shown round, on the login screen too.")
                                               : qsTr("Put a picture in your Pictures folder, then choose it here.")
               color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
        Flickable {
            width: parent.width
            height: Math.min(300, picGrid.implicitHeight)
            contentHeight: picGrid.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Grid {
                id: picGrid
                columns: 6
                spacing: 8
                Repeater {
                    model: picDialog.pictures
                    delegate: Rectangle {
                        id: pic
                        required property var modelData
                        width: (picGrid.parent.width - 40) / 6; height: width
                        radius: page.c.square ? 0 : 8
                        clip: true
                        color: Qt.alpha(page.t.text, 0.08)
                        border.width: picMouse.containsMouse ? 2 : 0; border.color: page.t.accent
                        Image { anchors.fill: parent; anchors.margins: 3; source: "file://" + pic.modelData.path; fillMode: Image.PreserveAspectCrop
                                sourceSize: Qt.size(160, 160); asynchronous: true }
                        Accessible.role: Accessible.Button
                        Accessible.name: pic.modelData.name
                        MouseArea { id: picMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: { Accounts.setPicture(pic.modelData.path); page.dialog = "" } }
                        HoverTip { target: pic; hovered: picMouse.containsMouse; text: pic.modelData.name }
                    }
                }
            }
        }
        Row {
            anchors.right: parent.right
            PushButton { text: qsTr("Cancel"); onClicked: page.dialog = "" }
        }
    }
}
