import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Hardware › Fingerprint reader (canvas board "Fingerprint
// rules", step Readers): the reader, its maker and whether it matches on its
// own chip, a test of your own finger (nothing unlocked, no miss counted),
// and in plain words what's wrong when something is: not supported yet, no
// reader, the lid closed, a different reader.
Column {
    id: rc
    spacing: 10
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var blue: Paint.hue("#2563EB", t, c)
    readonly property color accent: c.mono ? "#000000" : t.dark ? "#A78BFA" : "#9333EA"
    readonly property var st: Fingers.status
    readonly property var rd: st.reader || ({})
    readonly property string ids: rd.ids || ""
    readonly property bool unsupported: !rd.present && ids.indexOf("unsupported") >= 0
    readonly property string fp24: "M12 10.8v4.2 M9.2 9.6a2.9 2.9 0 0 1 5.6 0v6.2 M14.8 18.6a6.6 6.6 0 0 1-.7 1.7 M6.6 15.2V9.8a5.4 5.4 0 0 1 10.8 0v2.4 M9.2 13.4v2.8a5 5 0 0 0 1.4 3.4 M4 12.4V9.8a8 8 0 0 1 16 0v3 M5.8 4.6a10.2 10.2 0 0 1 12.4 0"
    // Pictures for the docs (ZIRAH_FINGERS_SHEET=reader): scrolled into view
    Timer {
        interval: 1200
        running: Fingers.sampleSheet === "reader"
        onTriggered: { const w = rc.Window.window; if (w && w.scrollToItem) w.scrollToItem(rc) }
    }
    visible: Fingers.service
    width: parent ? parent.width : 600

    Row {
        spacing: 10
        Text { id: title; text: qsTr("Fingerprint reader"); color: rc.c.text; font.family: rc.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
               Accessible.role: Accessible.Heading; Accessible.name: text }
        Rectangle {
            anchors.verticalCenter: title.verticalCenter
            visible: rc.rd.present === true
            width: readyText.implicitWidth + 26; height: 20; radius: rc.c.square ? 0 : 10
            color: rc.c.mono ? "#FFFFFF" : Paint.alpha(rc.c.ok, 0.14); border.width: rc.c.mono ? 1 : 0; border.color: "#000000"
            Row { anchors.centerIn: parent; spacing: 4
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 2.6; path: "M5 12.5l4.5 4.5L19 7.5"; color: rc.c.mono ? "#000000" : rc.c.ok }
                Text { id: readyText; text: qsTr("Ready"); color: rc.c.mono ? "#000000" : rc.c.ok; font.family: rc.t.font; font.pixelSize: Theme.fs(11) } }
        }
    }

    // ---- the reader ----
    PageHero {
        visible: rc.rd.present === true
        width: parent.width
        hue: "#2563EB"
        padding: 16
        Row {
            width: parent.width
            spacing: 20
            // a laptop, the reader in the power button lit
            Item {
                width: 150; height: 92
                Rectangle { x: 18; width: 114; height: 66; radius: 4; color: rc.c.mono ? "#FFFFFF" : rc.t.dark ? "#3F3F46" : "#E2E8F0"; border.width: 1.5; border.color: rc.c.mono ? "#000000" : "#475569"
                    Rectangle { x: 6; y: 6; width: 102; height: 54; color: rc.c.mono ? "#000000" : "#1E293B" } }
                Rectangle { y: 66; width: 150; height: 22; radius: 4; color: rc.c.mono ? "#FFFFFF" : rc.t.dark ? "#52525B" : "#CBD5E1"; border.width: 1.5; border.color: rc.c.mono ? "#000000" : "#475569"
                    Rectangle { x: 132; y: 5; width: 10; height: 10; radius: 5; color: rc.accent } }
            }
            Column {
                width: parent.width - 170
                spacing: 4
                Text { text: rc.rd.name || qsTr("Fingerprint reader"); color: rc.c.text; font.family: rc.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Repeater {
                    model: [
                        [qsTr("USB ID"), rc.ids !== "" ? rc.ids.split(",")[0] : qsTr("not on USB (built in, or a test reader)")],
                        [qsTr("Driver"), qsTr("libfprint 1.94.9, through fprintd 1.94.5")],
                        [qsTr("Matching"), rc.rd.onChip ? qsTr("On the reader’s own chip") : qsTr("By this computer (a template, root only)")],
                        [qsTr("Touches to add a finger"), String(rc.rd.stages || "—")],
                        [qsTr("Your fingers on it"), String((rc.st.fingers || []).length)]
                    ]
                    delegate: Row {
                        required property var modelData
                        spacing: 10
                        Text { width: 150; text: modelData[0]; color: rc.c.muted; font.family: rc.t.font; font.pixelSize: Theme.fs(11.5) }
                        Text { text: modelData[1]; color: rc.c.text; font.family: rc.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
        }
    }

    // ---- test a finger ----
    Card {
        visible: rc.rd.present === true && (rc.st.fingers || []).length > 0
        width: parent.width
        Item {
            width: parent.width; height: 58
            Rectangle {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                width: 34; height: 34; radius: 17
                readonly property color ink: Fingers.testState === "matched" ? rc.c.ok : (Fingers.testState === "missed" || Fingers.testState === "retry") ? rc.c.warn : rc.accent
                color: rc.c.mono ? "#FFFFFF" : Paint.alpha(ink, 0.14); border.width: 2; border.color: rc.c.mono ? "#000000" : ink
                PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; path: Fingers.testState === "matched" ? "M5 12.5l4.5 4.5L19 7.5" : rc.fp24; color: rc.c.mono ? "#000000" : parent.ink }
            }
            Column {
                x: 60; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 60 - testButton.width - 30
                Text {
                    text: Fingers.testState === "matched" ? qsTr("Matched in %1 s").arg(Fingers.testSeconds.toFixed(1))
                        : Fingers.testState === "missed" ? qsTr("Not a match")
                        : Fingers.testState === "waiting" ? qsTr("Touch the reader…")
                        : Fingers.testState === "retry" ? qsTr("Lift your finger, then touch again")
                        : qsTr("Test a finger")
                    color: rc.c.text; font.family: rc.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text { width: parent.width; wrapMode: Text.Wrap
                       text: qsTr("A test checks one of your own fingers, without signing in or counting a miss.")
                       color: rc.c.muted; font.family: rc.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            PushButton {
                id: testButton
                anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                fontSize: 12
                text: Fingers.testState === "waiting" || Fingers.testState === "retry" ? qsTr("Stop") : qsTr("Test a finger")
                onClicked: Fingers.testState === "waiting" || Fingers.testState === "retry" ? Fingers.stopTest() : Fingers.test()
            }
        }
    }

    // ---- when something's wrong ----
    Row {
        width: parent.width
        spacing: 10
        visible: !rc.rd.present || rc.st.lid === true || (rc.st.now || {}).lock === "reader"
        readonly property real tile: width
        Card {
            width: parent.width
            padding: 14
            readonly property string kind: rc.unsupported ? "unsupported" : !rc.rd.present ? "none" : rc.st.lid === true ? "lid" : "reader"
            Row {
                width: parent.width
                spacing: 12
                Rectangle {
                    width: 30; height: 30; radius: 15
                    readonly property color ink: parent.parent.kind === "unsupported" || parent.parent.kind === "reader" ? rc.c.warn : rc.c.muted
                    color: rc.c.mono ? "#FFFFFF" : Paint.alpha(ink, 0.14); border.width: 1.5; border.color: rc.c.mono ? "#000000" : ink
                    PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; color: rc.c.mono ? "#000000" : parent.ink
                               path: parent.parent.parent.kind === "none" ? "M7 7l10 10 M17 7L7 17" : parent.parent.parent.kind === "lid" ? "M4 6h16v10H4z M8 20h8" : "M12 4l9 16H3z M12 10v4 M12 17h.01" }
                }
                Column {
                    width: parent.width - 42 - (pwButton.visible ? pwButton.width + 12 : 0)
                    spacing: 3
                    Text {
                        text: ({ unsupported: qsTr("Not supported yet"), none: qsTr("No reader"), lid: qsTr("Lid closed"),
                                 reader: qsTr("A different reader appeared: fingers are paused") })[parent.parent.parent.kind]
                        color: rc.c.text; font.family: rc.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text { visible: parent.parent.parent.kind === "unsupported"; text: rc.ids.split(",").filter((s) => s.indexOf("unsupported") >= 0).map((s) => s.split(" ")[0]).join(", ")
                           color: rc.c.muted; font.family: rc.t.monoFont; font.pixelSize: Theme.fs(11) }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: ({ unsupported: qsTr("This computer has a fingerprint reader Zirah can’t use yet (libfprint 1.94.9 doesn’t drive it), so fingers aren’t offered anywhere. Zirah looks again after each update. A USB reader from libfprint’s list works instead."),
                                 none: qsTr("This computer has no fingerprint reader, so Users doesn’t show the Fingerprints card. Plugging in a supported USB reader adds it; USBGuard asks first."),
                                 lid: qsTr("The reader is under the lid, so every question goes straight to the password. Opening the lid brings the ring back."),
                                 reader: qsTr("Your fingers were set up while another reader was here. Type your password, then they work on this one if it has them.") })[parent.parent.parent.kind]
                        color: rc.c.muted; font.family: rc.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                PushButton {
                    id: pwButton
                    visible: parent.parent.kind === "reader"
                    anchors.verticalCenter: parent.verticalCenter
                    primary: true; fontSize: 12
                    text: qsTr("Type password…")
                    onClicked: Fingers.usePassword()
                }
            }
        }
    }
}
