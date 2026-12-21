import QtQuick
import Zirah.Ui
import Zirah.DiskUsage

// Erase a whole drive or disk: what would be lost, a warning when it holds
// Zirah Backup's copies or is the Zirah USB stick, what it becomes after,
// and the Erase button only wakes once you've typed the drive's name.
// Your password comes after that.
Item {
    id: dlg
    anchors.fill: parent
    visible: false
    z: 60
    property var disk: ({})
    property string after: "shared"          // shared | zirah (inside) | password (plugged in)
    property real cornerRadius: 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool usb: disk.removable === true
    readonly property var parts: (disk.segments || []).filter(s => s.kind === "part")
    readonly property real usedAll: parts.reduce((a, s) => a + Math.max(0, s.used), 0)
    readonly property bool typedOk: typed.text.trim().toLowerCase() === String(disk.title || "").toLowerCase()
    readonly property bool passOk: after !== "password" || (pass1.text.length >= 8 && pass1.text === pass2.text)

    // Just before erasing: what the drive becomes (shared | password | zirah), for the Now/After pictures
    signal erasing(string kind, string name)
    function open(d) {
        disk = d
        after = "shared"
        typed.text = ""
        pass1.text = ""; pass2.text = ""
        placeName.text = (d.removable ? (d.model || d.title) : d.title).slice(0, d.removable ? 15 : 40)
        visible = true
        typed.input.forceActiveFocus()
    }
    function close() { visible = false; pass1.text = ""; pass2.text = "" }
    Keys.onEscapePressed: close()

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.4); radius: dlg.cornerRadius }
    MouseArea { anchors.fill: parent; onClicked: dlg.close() }

    // The theme's solid pop-up surface (as ConfirmDialog), not the see-through card colour
    Glass {
        id: box
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(500, parent.width - 48)
        height: Math.min(col.implicitHeight + 44, parent.height - 48)
        MouseArea { anchors.fill: parent }   // clicks inside stay inside
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        Flickable {
            anchors.fill: parent; anchors.margins: 22
            contentHeight: col.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: col
                width: parent.width
                spacing: 10
                Text {
                    id: title
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Erase %1?").arg(dlg.disk.title || "")
                    color: dlg.c.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Everything on it goes, and can’t be brought back:"); color: dlg.c.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(13) }
                // What would be lost
                Rectangle {
                    width: parent.width; height: lostCol.implicitHeight + 20
                    radius: dlg.c.square ? 0 : 8
                    color: dlg.c.mono ? "transparent" : Qt.rgba(Qt.color(dlg.c.bad).r, Qt.color(dlg.c.bad).g, Qt.color(dlg.c.bad).b, 0.1)
                    border.width: dlg.c.mono ? 1 : 0; border.color: dlg.c.text
                    PathIcon {
                        x: 12; y: 12; size: 20; lineWidth: 1.8; color: dlg.c.mono ? dlg.c.text : dlg.c.bad
                        path: dlg.usb ? "M8 3h8v6H8z M6 9h12v12H6z M10 5v2 M14 5v2" : "M3 13h18v6H3z M5 13l2-7h10l2 7 M17 16h.01"
                    }
                    Column {
                        id: lostCol
                        x: 42; y: 10; width: parent.width - 54; spacing: 2
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: (dlg.disk.title || "") + " · " + (dlg.usedAll > 0 ? qsTr("%1 of files").arg(Parts.size(dlg.usedAll)) : qsTr("%n part(s)", "", dlg.parts.length))
                            color: dlg.c.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: dlg.parts.slice(0, 5).map(s => s.name + " " + Parts.size(s.size)).join(" · ") + (dlg.parts.length > 5 ? " …" : "")
                            color: dlg.c.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                WarnNote { visible: dlg.disk.backup === true; text: qsTr("It holds Zirah Backup’s copies of this computer. After erasing, this computer has no backup until the next one.") }
                WarnNote { visible: dlg.disk.stick === true; text: qsTr("It’s the Zirah USB stick: Repair and starting from the stick stop working until you make a new one with USB Maker.") }
                WarnNote { visible: (dlg.disk.windows || {}).version !== undefined; text: qsTr("Windows is on it. Erasing removes Windows and everything in it.") }

                Text { topPadding: 4; text: qsTr("Afterwards"); color: dlg.c.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Grid {
                    width: parent.width; columns: width > 380 ? 2 : 1; spacing: 8
                    Pick {
                        width: parent.columns === 2 ? (parent.width - 8) / 2 : parent.width
                        title: qsTr("Shared"); note: qsTr("One place that works everywhere (exFAT)")
                        on: dlg.after === "shared"; onChosen: dlg.after = "shared"
                    }
                    Pick {
                        width: parent.columns === 2 ? (parent.width - 8) / 2 : parent.width
                        title: dlg.usb ? qsTr("Locked with a password") : qsTr("Zirah only")
                        note: dlg.usb ? qsTr("Encrypted; asks for it when plugged in. Linux only.") : qsTr("Encrypted, opens with Your files at start")
                        on: dlg.after !== "shared"; onChosen: dlg.after = dlg.usb ? "password" : "zirah"
                    }
                }
                Text { topPadding: 4; text: qsTr("Its name in Files"); color: dlg.c.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Field { id: placeName; width: parent.width; name: qsTr("Its name in Files"); Component.onCompleted: input.maximumLength = 40 }
                Column {
                    visible: dlg.after === "password"
                    width: parent.width; spacing: 8
                    Field { id: pass1; width: parent.width; name: qsTr("Password"); placeholder: qsTr("Password, at least 8 characters"); Component.onCompleted: input.echoMode = TextInput.Password }
                    Field { id: pass2; width: parent.width; name: qsTr("Password again"); placeholder: qsTr("The same again"); warn: pass2.text !== "" && pass2.text !== pass1.text; Component.onCompleted: input.echoMode = TextInput.Password }
                }
                Text {
                    topPadding: 4; width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Type the drive’s name to erase it: %1").arg(dlg.disk.title || "")
                    color: dlg.c.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                Field {
                    id: typed
                    width: parent.width
                    name: qsTr("Type the drive’s name")
                    placeholder: dlg.disk.title || ""
                    onAccepted: if (eraseButton.enabled) eraseButton.clicked()
                }
                Item {
                    width: parent.width; height: 40
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Then your password"); color: dlg.c.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(12) }
                    Row {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        spacing: 10
                        PushButton { text: qsTr("Cancel"); onClicked: dlg.close() }
                        PushButton {
                            id: eraseButton
                            danger: true
                            text: qsTr("Erase…")
                            enabled: dlg.typedOk && dlg.passOk && placeName.text.trim() !== "" && !Parts.job.running
                            onClicked: {
                                dlg.erasing(dlg.after, placeName.text.trim())
                                Parts.erase(dlg.disk.path, dlg.after, placeName.text, dlg.after === "password" ? pass1.text : "")
                                dlg.close()
                            }
                        }
                    }
                }
            }
        }
    }

    component WarnNote: Rectangle {
        id: wn
        property string text: ""
        width: parent ? parent.width : 200
        height: wnText.implicitHeight + 18
        radius: dlg.c.square ? 0 : 8
        color: dlg.c.mono ? "transparent" : Qt.rgba(0.96, 0.62, 0.04, 0.15)
        border.width: dlg.c.mono ? 1 : 0; border.color: dlg.c.text
        PathIcon { x: 10; y: 10; size: 15; lineWidth: 2; color: dlg.c.mono ? dlg.c.text : (dlg.t.dark ? "#FBBF24" : "#B45309"); path: "M12 4l9 16H3z M12 10v4 M12 17h.01" }
        Text { id: wnText; x: 33; y: 9; width: parent.width - 43; wrapMode: Text.Wrap; text: wn.text; color: dlg.c.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5) }
    }
    component Pick: Rectangle {
        id: pk
        property string title: ""
        property string note: ""
        property bool on: false
        signal chosen()
        height: pkCol.implicitHeight + 18
        radius: dlg.c.square ? 0 : 8
        readonly property color acc: dlg.c.mono ? dlg.c.text : dlg.t.accent
        color: on && !dlg.c.mono ? Qt.rgba(acc.r, acc.g, acc.b, 0.12) : (pkMouse.containsMouse ? dlg.c.hover : "transparent")
        border.width: on ? 2 : 1
        border.color: on ? acc : dlg.c.divider
        activeFocusOnTab: true
        Accessible.role: Accessible.RadioButton
        Accessible.name: title
        Accessible.checked: on
        Keys.onSpacePressed: chosen()
        Column {
            id: pkCol
            x: 12; y: 9; width: parent.width - 24; spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: pk.title; color: dlg.c.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: pk.note; color: dlg.c.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(12) }
        }
        MouseArea { id: pkMouse; anchors.fill: parent; hoverEnabled: true; onClicked: pk.chosen() }
    }
}
