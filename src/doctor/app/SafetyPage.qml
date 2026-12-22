import QtQuick
import Zirah.Ui
import Zirah.Doctor

// Safety (board DoctorAround › Safety): viruses on the left, the settings that
// keep this computer safe on the right. Doctor is the front door: Virus check
// does the checking (its add-on), Security Center changes the settings; this
// page reads them from the real things (SafetyCheck, VirusScan) and opens
// those. Nothing here runs in the background.
DocPage {
    id: page
    title: qsTr("Safety")
    text: qsTr("Viruses, and the settings that keep this computer safe. Doctor reads them; Security Center changes them.")
    move: "reads"
    say: SafetyCheck.read && SafetyCheck.of > 0 && SafetyCheck.on === SafetyCheck.of ? qsTr("All of them are on.") : ""

    Component.onCompleted: {
        SafetyCheck.refreshGlance()
        VirusScan.refreshGlance()
    }

    readonly property real contentWidth: Math.min(page.innerWidth, 1300)
    readonly property bool side: contentWidth >= 860

    function esc(s) { return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }

    // ---- small pieces ----
    component Pill: Rectangle {
        id: pill
        property string tone: "info"
        property string text: ""
        readonly property var tn: DoctorLook.tone(tone)
        width: pillText.implicitWidth + 18; height: 20
        radius: DoctorLook.pillR
        color: DoctorLook.mono ? DoctorLook.paper : tn.soft
        border.width: DoctorLook.mono ? 1 : 0
        border.color: DoctorLook.ink
        Text { id: pillText; anchors.centerIn: parent; text: pill.text; color: DoctorLook.mono ? DoctorLook.ink : pill.tn.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
    }
    // A way to check: its icon, what it does and how long, the whole row a button
    component Choice: Rectangle {
        id: choice
        property string area: "safety"
        property string icon: ""
        property string title: ""
        property string sub: ""
        signal activated()
        width: parent ? parent.width : 0
        height: Math.max(46, choiceText.height + 16)
        radius: DoctorLook.itemR
        color: DoctorLook.mono ? DoctorLook.paper : choiceMouse.containsMouse ? DoctorLook.mix(DoctorLook.card, DoctorLook.hue(area).fill, 0.08) : DoctorLook.card
        border.width: activeFocus ? 2 : 1
        border.color: activeFocus ? DoctorLook.accent : DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: title
        Accessible.description: sub
        Accessible.onPressAction: choice.activated()
        Keys.onReturnPressed: choice.activated()
        Keys.onSpacePressed: choice.activated()
        AreaIcon { id: tile; x: 10; anchors.verticalCenter: parent.verticalCenter; area: choice.area; icon: choice.icon; size: 30 }
        Column {
            id: choiceText
            x: tile.x + tile.width + 10
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 34
            spacing: 1
            Text { width: parent.width; text: choice.title; elide: Text.ElideRight; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; text: choice.sub; wrapMode: Text.Wrap; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        PathIcon { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: DoctorLook.icons.arrow; color: DoctorLook.muted }
        MouseArea { id: choiceMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: choice.activated() }
    }
    // Toggle, reachable from the keyboard too
    component KeySwitch: Item {
        id: ks
        property bool checked: false
        property string name: ""
        signal toggled(bool on)
        width: sw.implicitWidth + 6; height: sw.implicitHeight + 6
        activeFocusOnTab: true
        Accessible.role: Accessible.CheckBox
        Accessible.name: name
        Accessible.checked: checked
        Accessible.onToggleAction: ks.toggled(!ks.checked)
        Accessible.onPressAction: ks.toggled(!ks.checked)
        Keys.onSpacePressed: ks.toggled(!ks.checked)
        Keys.onReturnPressed: ks.toggled(!ks.checked)
        Rectangle { anchors.fill: parent; radius: DoctorLook.square ? 0 : height / 2; color: "transparent"; border.width: ks.activeFocus ? 2 : 0; border.color: DoctorLook.accent }
        Toggle { id: sw; x: 3; y: 3; width: implicitWidth; height: implicitHeight; checked: ks.checked; name: ks.name; Accessible.ignored: true; onToggled: (on) => ks.toggled(on) }
    }
    // One setting: its mark, its name, its state in its tone's ink, a line, and where it's changed
    component SafeRow: Item {
        id: row
        property var item: ({})
        readonly property string tone: item.tone || "none"
        width: parent ? parent.width : 0
        height: Math.max(rowWords.height, rowButton.visible ? rowButton.height : 0) + 20
        Accessible.role: Accessible.StaticText
        Accessible.name: (item.name || "") + ": " + (item.state || "") + ". " + (item.detail || "")
        Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
        StatusIcon { id: mark; y: 11; tone: row.tone; size: 24 }
        Column {
            id: rowWords
            x: 36; y: 10
            width: parent.width - x - (rowButton.visible ? rowButton.width + 12 : 0)
            spacing: 2
            Text { width: parent.width; text: row.item.name || ""; elide: Text.ElideRight; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
            Text {
                width: parent.width
                textFormat: Text.StyledText
                text: "<b><font color=\"" + (DoctorLook.mono ? DoctorLook.ink : DoctorLook.tone(row.tone).ink) + "\">" + page.esc(row.item.state || "") + "</font></b> · " + page.esc(row.item.detail || "")
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.12
            }
        }
        PushButton {
            id: rowButton
            visible: (row.item.button || "") !== "" && (row.item.action || "") !== ""
            anchors.right: parent.right
            y: 10
            text: row.item.button || ""
            fontSize: 12.5
            onClicked: Doctor.run(row.item.action)
        }
    }

    // ---- the two cards ----
    Flow {
        width: page.contentWidth
        spacing: 14

        // Viruses: the front door to Virus check
        DocCard {
            id: virusCard
            width: page.side ? Math.max(320, Math.round(page.contentWidth * 0.4)) : page.contentWidth
            spacing: 12
            Row {
                width: parent.width
                spacing: 12
                AreaIcon { area: "virus"; icon: DoctorLook.icons.bug; size: 40 }
                Column {
                    width: parent.width - 52
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text { width: parent.width; text: qsTr("Check for viruses"); wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
                    Text { width: parent.width; text: qsTr("Looks only when you ask. Nothing runs in the background."); wrapMode: Text.Wrap; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
            }

            // Without the add-on: said plainly; Virus check's first page offers it
            Column {
                visible: !VirusScan.addon
                width: parent.width
                spacing: 10
                Text {
                    width: parent.width
                    text: qsTr("Virus check isn’t added on this computer, so nothing is checked. It’s an add-on of about 5 MB, with 113 MB for its list of known viruses, and Virus check adds it when you ask.")
                    wrapMode: Text.Wrap
                    color: DoctorLook.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                }
                PushButton { text: qsTr("Open Virus check"); primary: true; fontSize: 12.5; onClicked: Doctor.run("do:virus:pick") }
            }

            // The last check, in Virus check's own words: never "safe", at most "No known virus found"
            Rectangle {
                id: lastBox
                visible: VirusScan.addon
                width: parent.width
                height: lastRow.height + 20
                radius: DoctorLook.itemR
                readonly property string tone: VirusScan.last.tone === "bad" ? "bad" : "info"
                color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.tone(tone).soft
                border.width: 1
                border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.tone(tone).line
                Accessible.role: Accessible.StaticText
                Accessible.name: lastTitle.text + ". " + lastDetail.text
                Row {
                    id: lastRow
                    x: 12; y: 10
                    width: parent.width - 24
                    spacing: 10
                    PathIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 20; lineWidth: 2
                        path: VirusScan.last.tone === "bad" ? DoctorLook.icons.warn : DoctorLook.icons.shield
                        color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.tone(lastBox.tone).ink
                    }
                    Column {
                        width: parent.width - 30
                        spacing: 1
                        Text {
                            id: lastTitle
                            width: parent.width
                            text: VirusScan.last.words || qsTr("Not checked yet")
                            wrapMode: Text.Wrap
                            color: DoctorLook.text
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold
                        }
                        Text {
                            id: lastDetail
                            width: parent.width
                            text: VirusScan.last.name ? qsTr("%1, %2 · %3").arg(VirusScan.last.name).arg(Doctor.day(VirusScan.last.when)).arg(VirusScan.last.detail)
                                                      : qsTr("Pick what to check below.")
                            wrapMode: Text.Wrap
                            color: DoctorLook.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }

            Column {
                visible: VirusScan.addon
                width: parent.width
                spacing: 8
                Choice {
                    area: "safety"; icon: DoctorLook.icons.folder
                    title: qsTr("Check Downloads")
                    sub: VirusScan.downloadsIn !== "" ? VirusScan.downloadsIn : qsTr("Where files from the internet land")
                    onActivated: Doctor.run("do:virus:downloads")
                }
                Choice {
                    area: "disk"; icon: DoctorLook.icons.plug
                    title: qsTr("Check a stick, a folder or a file…")
                    sub: qsTr("Before you open what’s on it")
                    onActivated: Doctor.run("do:virus:pick")
                }
                Choice {
                    area: "updates"; icon: DoctorLook.icons.disk
                    title: qsTr("Check all your files")
                    sub: VirusScan.everythingIn !== "" ? qsTr("%1; you can go on working").arg(VirusScan.everythingIn) : qsTr("It takes a while; you can go on working")
                    onActivated: Doctor.run("do:virus:home")
                }
            }

            // Whether the check-up looks at Downloads (only while the add-on is there)
            Item {
                visible: VirusScan.addon
                width: parent.width
                height: Math.max(switchWords.height, inCheckUp.height) + 16
                Rectangle { width: parent.width; height: 1; color: DoctorLook.line }
                Column {
                    id: switchWords
                    y: 9
                    width: parent.width - inCheckUp.width - 12
                    spacing: 1
                    Text { width: parent.width; text: qsTr("In the check-up, look at Downloads too"); wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; text: qsTr("Only while Virus check is added"); wrapMode: Text.Wrap; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                KeySwitch {
                    id: inCheckUp
                    anchors.right: parent.right
                    y: 9 + Math.max(0, (switchWords.height - height) / 2)
                    name: qsTr("In the check-up, look at Downloads too")
                    checked: VirusScan.insideCheckUp
                    onToggled: (on) => { VirusScan.insideCheckUp = on }
                }
            }

            // The last few checks, any of them (the window's and the check-up's)
            Column {
                visible: VirusScan.addon && VirusScan.recent.length > 0
                width: parent.width
                spacing: 6
                SectionHead { text: qsTr("Recent checks") }
                Repeater {
                    model: VirusScan.recent
                    delegate: Item {
                        required property var modelData
                        width: parent.width
                        height: Math.max(recentName.implicitHeight, recentWords.implicitHeight)
                        Accessible.role: Accessible.StaticText
                        Accessible.name: recentDay.text + ", " + recentName.text + ": " + recentWords.text
                        Rectangle {
                            id: recentDot
                            y: (parent.height - height) / 2
                            width: 8; height: 8; radius: DoctorLook.square ? 0 : 4
                            color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.tone(modelData.tone === "bad" ? "bad" : "none").fill
                        }
                        Text { id: recentDay; x: 16; width: 56; text: Doctor.day(modelData.when); elide: Text.ElideRight; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        Text { id: recentName; x: 76; width: parent.width - x - recentWords.width - 10; text: modelData.name; elide: Text.ElideMiddle; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        Text {
                            id: recentWords
                            anchors.right: parent.right
                            width: Math.min(implicitWidth, parent.width * 0.5)
                            text: modelData.words
                            elide: Text.ElideRight
                            color: modelData.tone === "bad" && !DoctorLook.mono ? DoctorLook.tone("bad").ink : DoctorLook.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }

            Text {
                width: parent.width
                text: qsTr("Doctor is the front door: Virus check and its add-on (ClamAV) do the checking, as before.")
                wrapMode: Text.Wrap
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Text {
                visible: VirusScan.addon
                text: qsTr("Locked-away files and Virus check’s settings")
                color: DoctorLook.accent
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                font.underline: awayMouse.containsMouse || activeFocus
                activeFocusOnTab: true
                Accessible.role: Accessible.Link
                Accessible.name: text
                Accessible.onPressAction: Doctor.run("do:virus:settings")
                Keys.onReturnPressed: Doctor.run("do:virus:settings")
                Keys.onSpacePressed: Doctor.run("do:virus:settings")
                MouseArea { id: awayMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Doctor.run("do:virus:settings") }
            }
        }

        // The settings, each read from the real thing
        DocCard {
            width: page.side ? page.contentWidth - virusCard.width - 14 : page.contentWidth
            spacing: 6
            Item {
                width: parent.width
                height: Math.max(safetyHead.height, 40)
                AreaIcon { id: safetyIcon; area: "safety"; icon: DoctorLook.icons.shield; size: 40 }
                Column {
                    id: safetyHead
                    x: 52
                    width: parent.width - x - countPill.width - 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text { width: parent.width; text: qsTr("Safety check-up"); wrapMode: Text.Wrap; color: DoctorLook.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold; Accessible.role: Accessible.Heading }
                    Text { width: parent.width; text: qsTr("Read from the real settings, not guessed from the security level"); wrapMode: Text.Wrap; color: DoctorLook.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
                Pill {
                    id: countPill
                    visible: SafetyCheck.read
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    tone: SafetyCheck.on === SafetyCheck.of ? "ok" : "warn"
                    text: qsTr("%1 of %2 on").arg(SafetyCheck.on).arg(SafetyCheck.of)
                }
            }
            Text {
                visible: !SafetyCheck.read
                width: parent.width
                height: 48
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Reading the settings…")
                color: DoctorLook.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
            Column {
                width: parent.width
                spacing: 0
                Repeater {
                    model: SafetyCheck.rows
                    delegate: SafeRow {
                        required property var modelData
                        item: modelData
                    }
                }
                Rectangle { visible: SafetyCheck.rows.length > 0; width: parent.width; height: 1; color: DoctorLook.line }
            }
            Item { width: 1; height: 4 }
            Row {
                width: parent.width
                spacing: 12
                PushButton { id: openSc; text: qsTr("Open Security Center"); fontSize: 12.5; onClicked: Doctor.openSettings("security") }
                Text {
                    width: parent.width - openSc.width - 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Security Center changes these. Doctor only reads them.")
                    wrapMode: Text.Wrap
                    color: DoctorLook.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }
}
