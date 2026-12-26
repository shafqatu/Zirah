import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Widgets
import Zirah.WidgetHost

// "Key for “Air quality”" (the canvas board WidgetKeys, step "Asking for the
// key"): the widget host's own card, outside the widget's walls, when a
// widget's "Needs your key" face or Control Panel's Change… asks. The widget
// can't draw it, change it or read what's pasted (widgets never get the
// keyboard). The key goes to the keyring; it's never shown again.
Window {
    id: win
    readonly property var t: Theme.t
    readonly property var k: Host.keyCard
    readonly property bool open: k.widget !== undefined
    readonly property bool mono: t.style === "mono"
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property bool square: t.popRadius === 0
    readonly property bool rtl: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color accent: t.accent

    screen: {
        for (const s of Qt.application.screens) if (s.name === k.screen) return s
        return Qt.application.screens[0]
    }
    width: screen ? screen.width : 1280
    height: screen ? screen.height : 800
    color: "transparent"
    flags: Qt.FramelessWindowHint
    title: qsTr("Key for “%1”").arg(k.title || "")
    visible: false
    Component.onCompleted: WidgetLayer.setup(win, WidgetLayer.Overlay,
                                             WidgetLayer.AnchorTop | WidgetLayer.AnchorBottom | WidgetLayer.AnchorLeft | WidgetLayer.AnchorRight,
                                             -1, WidgetLayer.KeyboardExclusive, "zirah-widgets-key")
    onOpenChanged: {
        if (open) {
            key.text = ""
            visible = true
            requestActivate()
            key.input.forceActiveFocus()
        } else {
            key.text = ""
            visible = false
        }
    }

    // The desktop dimmed: a click outside the card is Cancel
    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, win.t.dark ? 0.35 : 0.22)
        MouseArea { anchors.fill: parent; onClicked: Host.cancelKey() }
    }

    Item {
        id: card
        width: 420
        height: body.implicitHeight + 36
        x: Math.round((win.width - width) / 2)
        y: Math.round(win.height * 0.2)
        focus: true
        Keys.onEscapePressed: Host.cancelKey()
        LayoutMirroring.enabled: win.rtl
        LayoutMirroring.childrenInherit: true
        MouseArea { anchors.fill: parent }   // (clicks stay on the card)

        Rectangle {
            visible: !win.square
            anchors.fill: parent; anchors.topMargin: 10; anchors.bottomMargin: -10
            radius: frame.radius + 4
            color: Qt.rgba(0, 0, 0, win.t.dark ? 0.4 : 0.2)
        }
        Rectangle {
            visible: win.square
            x: win.mono ? 3 : 2; y: x; width: parent.width; height: parent.height
            color: win.mono ? "#000000" : win.t.popBorder
        }
        Rectangle {
            id: frame
            anchors.fill: parent
            radius: win.square ? 0 : Math.max(win.t.popRadius, 14)
            color: win.t.popSolid
            border.width: win.t.style === "unix" ? 2 : 1
            border.color: win.t.dark || win.square ? win.t.popBorder : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.16)
        }

        Column {
            id: body
            x: 18; y: 18
            width: parent.width - 36
            spacing: 12

            // Whose card this is: Zirah's, not the widget's
            Row {
                spacing: 6
                PathIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 14
                    color: win.mono ? "#000000" : win.accent
                    path: "M12 3l7 3v5.5c0 4.4-3 8.1-7 9.5-4-1.4-7-5.1-7-9.5V6z"
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Zirah · widget keys")
                    color: win.t.muted
                    font.family: win.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
            }

            Row {
                width: parent.width
                spacing: 12
                Rectangle {
                    width: 46; height: 46
                    radius: win.square ? 0 : 12
                    gradient: win.mono || win.classic ? null : gold
                    color: win.mono ? "#FFFFFF" : "#B7791F"
                    border.width: win.mono || win.classic ? 1 : 0
                    border.color: "#000000"
                    Gradient {
                        id: gold
                        GradientStop { position: 0; color: "#FBBF24" }
                        GradientStop { position: 1; color: "#B45309" }
                    }
                    PathIcon {
                        anchors.centerIn: parent
                        size: 26
                        color: win.mono ? "#000000" : "#FFFFFF"
                        path: "M7.5 10a5.5 5.5 0 1 0 0 11a5.5 5.5 0 1 0 0-11z M11.4 14.6L21 5 M18 8l2.5 2.5 M15.5 10.5l2 2"
                    }
                }
                Column {
                    width: parent.width - 58
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        width: parent.width
                        text: qsTr("Key for “%1”").arg("\u2068" + (win.k.title || "") + "\u2069")
                        color: win.t.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                        wrapMode: Text.Wrap
                    }
                    Text {
                        width: parent.width
                        text: win.k.how === 1
                              ? qsTr("Sent only to %1, in the address as “%2”. %3 itself never sees it.")
                                  .arg("\u2066" + (win.k.host || "") + "\u2069").arg("\u2066" + (win.k.header || "").replace(/^\?/, "?\u2060") + "\u2069")
                                  .arg("\u2068" + (win.k.title || "") + "\u2069")
                              : qsTr("Sent only to %1, as the “%2” header. %3 itself never sees it.")
                                  .arg("\u2066" + (win.k.host || "") + "\u2069").arg("\u2066" + (win.k.header || "").replace(/^\?/, "?\u2060") + "\u2069")
                                  .arg("\u2068" + (win.k.title || "") + "\u2069")
                        color: win.t.muted
                        font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                        wrapMode: Text.Wrap
                    }
                }
            }

            Field {
                id: key
                width: parent.width
                height: 34
                mono: true
                placeholder: qsTr("Paste your key")
                name: qsTr("Key for “%1”").arg(win.k.title || "")
                warn: win.k.error !== undefined
                input.echoMode: TextInput.Password
                input.inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                onAccepted: if (Host.isKey(text)) Host.saveKey(text)
            }
            Text {
                visible: win.k.error !== undefined
                width: parent.width
                text: win.k.error || ""
                color: win.t.danger
                font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                wrapMode: Text.Wrap
            }

            // Another widget's key for the same site, copied (never shown)
            Repeater {
                model: win.k.reuse || []
                delegate: PushButton {
                    required property var modelData
                    fontSize: 12
                    icon: "M8 8h11v11H8z M5 16V5h11"
                    text: qsTr("Use the key “%1” has").arg("\u2068" + modelData.title + "\u2069")
                    enabled: !win.k.busy
                    onClicked: Host.reuseKey(modelData.widget)
                }
            }

            Text {
                visible: (win.k.link || "") !== ""
                text: qsTr("Get a key at %1 ↗").arg("\u2066" + (win.k.link || "").replace(/^https:\/\//, "") + "\u2069")
                color: win.mono ? "#000000" : win.accent
                font.family: win.t.font; font.pixelSize: Theme.fs(12); font.underline: hover.hovered
                HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: Host.openKeyLink(win.k.link) }
            }

            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton {
                    id: cancelButton
                    text: qsTr("Cancel")
                    onClicked: Host.cancelKey()
                    HoverHandler { id: cancelButtonHover }
                    HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; text: qsTr("Cancel") + " (Esc)" }
                }
                PushButton {
                    primary: true
                    text: qsTr("Save key")
                    enabled: !win.k.busy && Host.isKey(key.text)
                    onClicked: Host.saveKey(key.text)
                }
            }

            Text {
                width: parent.width
                text: qsTr("Drawn by Zirah outside the widget’s walls: the widget can’t draw this card, change it or read what you paste.")
                color: win.t.muted
                font.family: win.t.font; font.pixelSize: Theme.fs(11)
                lineHeight: 1.2
                wrapMode: Text.Wrap
            }
        }
    }
}
