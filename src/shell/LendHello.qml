import QtQuick
import Zirah.Ui
import Zirah.Shell

// Hello, the borrower's first screen (the board LendDesktop, step Hello): what's
// ready for them, what of the owner's is walled off and what the owner will see
// afterwards, their language and a PIN for when they step away. Once per lending.
Item {
    id: hello
    property ContextMenu menu: null
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var st: Lend.status
    readonly property string who: Lend.name
    readonly property string owner: Lend.ownerFirst
    readonly property double until: Number(st.until || 0)
    readonly property string kind: String(st.kind || "")
    readonly property string note: String(st.note || "").trim()   // the owner's, for them ("Some keys stick…")
    height: col.implicitHeight + 52
    focus: true

    property string language: {
        const l = String(Shell.prefs["region.languages"] || "").split(":")[0]
        return l !== "" ? l : "en_GB"
    }
    property string why: ""
    property bool waiting: false
    readonly property var ready: kind === "child"
        ? [["webapps", qsTr("Browser")], ["notes", qsTr("Notes")], ["calculator", qsTr("Calculator")], ["pictures", qsTr("Pictures")],
           ["camera", qsTr("Camera")], ["clocks", qsTr("Clocks")]]
        : kind === "others"
        ? [["webapps", qsTr("Browser")], ["files", qsTr("Files")], ["hardware", qsTr("Hardware")], ["drivers", qsTr("Drivers")],
           ["terminal", qsTr("Terminal")], ["notes", qsTr("Notes")]]
        : [["webapps", qsTr("Browser")], ["office", qsTr("Office")], ["files", qsTr("Files")], ["pictures", qsTr("Pictures")],
           ["videoplayer", qsTr("Video")], ["audioplayer", qsTr("Music")], ["notes", qsTr("Notes")], ["camera", qsTr("Camera")]]

    function start() {
        const pin = pinField.text
        if (pin !== "" && !/^[0-9]{4,8}$/.test(pin)) { why = qsTr("A PIN is 4 to 8 digits."); return }
        if (language !== String(Shell.prefs["region.languages"] || "").split(":")[0]) Shell.setPref("region.languages", language)
        if (pin === "") { LendDesk.helloDone(); return }
        why = ""
        waiting = true
        Lend.setPin(pin)
        pinField.text = ""
    }
    Connections {
        target: Lend
        enabled: hello.waiting
        function onPinSet() { hello.waiting = false; LendDesk.helloDone() }
        function onFailed(why) { hello.waiting = false; hello.why = why }
    }
    Keys.onReturnPressed: start()
    Keys.onEnterPressed: start()

    component Label: Text {
        color: Theme.c.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
        font.letterSpacing: 0.77; font.capitalization: Font.AllUppercase
        elide: Text.ElideRight
    }
    component Seen: Row {
        id: seen
        property string icon: ""
        property string text: ""
        spacing: 9
        PathIcon { size: 15; lineWidth: 2; color: Theme.c.muted; path: seen.icon; y: 1 }
        Text {
            width: seen.width - 24
            wrapMode: Text.Wrap
            text: seen.text
            color: Theme.c.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    Glass { anchors.fill: parent; kind: "menu"; radius: LendLook.sheetRadius }

    Column {
        id: col
        x: 28; y: 26
        width: parent.width - 56
        spacing: 18

        Row {
            spacing: 16
            LendKeyBadge { size: 52; anchors.verticalCenter: parent.verticalCenter }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: col.width - 68
                spacing: 4
                Text {
                    text: qsTr("Hi %1").arg(hello.who)
                    color: Theme.c.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.Bold
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: (hello.until > 0 ? qsTr("%1 has lent you this computer until %2. It’s a fresh desktop, just for you.").arg(hello.owner).arg(Lend.timeText(hello.until))
                                           : qsTr("%1 has lent you this computer until they take it back. It’s a fresh desktop, just for you.").arg(hello.owner))
                          // (a restart while it was lent, with their space in memory)
                          + (hello.st.thingsLost === true ? " " + qsTr("What you saved before the computer restarted is gone: it was kept only in memory.") : "")
                    color: Theme.c.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(14)
                }
            }
        }

        LendCard {
            visible: hello.note !== ""
            width: parent.width
            padX: 16; padY: 12
            spacing: 4
            Label { text: qsTr("A note from %1").arg(hello.owner) }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: hello.note
                textFormat: Text.PlainText
                color: Theme.c.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(14)
            }
        }

        Row {
            width: parent.width
            spacing: 14
            readonly property real tall: Math.max(readyCard.implicitHeight, walled.implicitHeight)
            LendCard {
                id: readyCard
                width: parent.width - 418 - 14
                height: parent.tall
                padX: 16; padY: 14
                spacing: 10
                Label { text: qsTr("Ready for you") }
                Flow {
                    width: parent.width
                    spacing: 4
                    Repeater {
                        model: hello.ready
                        delegate: Column {
                            id: tile
                            required property var modelData
                            width: 62
                            spacing: 4
                            FxIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 40; iconId: tile.modelData[0] }
                            Text {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                                text: tile.modelData[1]
                                color: Theme.c.muted
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: qsTr("Anything you save goes in “%1’s things”. Copy it to a stick before you give the computer back.").arg(hello.who)
                    color: Theme.c.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            LendCard {
                id: walled
                width: 418
                height: parent.tall
                padX: 16; padY: 14
                spacing: 12
                Item {
                    width: parent.width; height: 22
                    Label { anchors.verticalCenter: parent.verticalCenter; width: parent.width - lockedPill.width - 10; text: qsTr("%1’s, walled off").arg(hello.owner) }
                    LendPill { id: lockedPill; anchors.right: parent.right; tone: "ok"; icon: LendLook.lockPath; text: qsTr("Keyring locked") }
                }
                Row {
                    spacing: 2
                    LendSealed { size: 32; tileWidth: 75; icon: "documents"; label: qsTr("%1’s files").arg(hello.owner) }
                    LendSealed { size: 32; tileWidth: 75; icon: "passwords"; label: qsTr("Passwords") }
                    LendSealed { size: 32; tileWidth: 75; icon: "mail"; label: qsTr("Mail") }
                    LendSealed { size: 32; tileWidth: 75; icon: "webapps"; label: qsTr("%1’s browser").arg(hello.owner) }
                    LendSealed { size: 32; tileWidth: 75; icon: "containers"; label: qsTr("Lockers") }
                }
                Seen { width: parent.width; icon: LendLook.eyePath; text: qsTr("%1 will see which apps you opened and what you plugged in.").arg(hello.owner) }
                Seen { width: parent.width; icon: LendLook.eyeOffPath; text: qsTr("Not the sites you visit, and nothing inside your files.") }
            }
        }

        Item {
            width: parent.width
            height: langCol.implicitHeight
            Row {
                spacing: 16
                Column {
                    id: langCol
                    spacing: 8
                    Label { text: qsTr("Language") }
                    Dropdown {
                        width: 200
                        menu: hello.menu
                        options: LendDesk.languages.map(l => ({ value: l.code, label: l.label }))
                        current: hello.language
                        onPicked: (v) => hello.language = v
                    }
                }
                Column {
                    spacing: 8
                    Label { text: qsTr("A PIN for when you step away (if you like)") }
                    Field {
                        id: pinField
                        width: 230
                        name: qsTr("A PIN for when you step away (if you like)")
                        placeholder: qsTr("4 to 8 digits")
                        warn: hello.why !== ""
                        Component.onCompleted: {
                            input.echoMode = TextInput.Password
                            input.maximumLength = 8
                            input.inputMethodHints = Qt.ImhDigitsOnly
                        }
                        onEdited: hello.why = ""
                        onAccepted: hello.start()
                    }
                }
            }
            PushButton {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 38
                primary: true
                fontSize: 14
                padding: 20
                enabled: !hello.waiting
                icon: LendLook.arrowPath
                text: qsTr("Start")
                onClicked: hello.start()
            }
        }
        Text {
            visible: hello.why !== ""
            width: parent.width
            wrapMode: Text.Wrap
            text: hello.why
            color: LendLook.tone("bad").ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
    }
}
