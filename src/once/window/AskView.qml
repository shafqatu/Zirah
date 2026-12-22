import QtQuick
import Zirah.Ui
import Zirah.Once

// The question, with "Just this once" picked.
FocusScope {
    id: view
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var a: Once.ask
    property bool once: true
    signal closeRequested()
    implicitHeight: col.implicitHeight + 40
    focus: true
    Keys.onEscapePressed: view.closeRequested()
    Keys.onReturnPressed: view.go()
    Keys.onEnterPressed: view.go()
    function go() { if (once) Once.openOnce(); else Once.openNormally() }

    readonly property string about: {
        const s = []
        if (a.kind === "link") s.push(qsTr("The link is in a mail from someone you haven’t written to before."))
        else if (a.from && a.newSender) s.push(a.address ? qsTr("It came by mail from “%1” (%2), who you haven’t written to before.").arg(a.from).arg(a.address)
                                                         : qsTr("It came by mail from “%1”, who you haven’t written to before.").arg(a.from))
        else if (a.from) s.push(qsTr("It came by mail from “%1”.").arg(a.from))
        else if (a.site) s.push(qsTr("It was downloaded from %1.").arg(a.site))
        if (a.macros) s.push(qsTr("It carries macros: small programs inside a document."))
        return s.join(" ")
    }

    Column {
        id: col
        x: 22; y: 20
        width: parent.width - 44
        spacing: 14

        Row {
            width: parent.width
            spacing: 14
            OnceIcon { id: pic; size: 48; kind: view.a.kind || ""; type: view.a.type || "" }
            Column {
                width: parent.width - pic.width - 14
                spacing: 3
                Text {
                    width: parent.width; wrapMode: Text.WrapAtWordBoundaryOrAnywhere; maximumLineCount: 3; elide: Text.ElideRight
                    text: qsTr("Open %1?").arg(view.a.name || "")
                    textFormat: Text.PlainText
                    color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width; wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    visible: text !== ""
                    text: view.about
                    textFormat: Text.PlainText
                    lineHeight: 1.12
                    color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }

        Column {
            width: parent.width
            spacing: 8
            Repeater {
                model: [
                    { once: true, title: qsTr("Just this once"),
                      text: view.a.kind === "link" ? qsTr("In a fresh Firefox, in a locker of its own: no cookies, no history, no saved passwords. Gone when you close it.")
                                                   : qsTr("In %1, in a locker of its own: no internet, no other files of yours. Gone when you close it.").arg(view.a.app || "") },
                    { once: false, title: qsTr("Open normally"),
                      text: view.a.kind === "link" ? qsTr("In your own browser, like any link.")
                          : view.a.macros ? qsTr("In %1, like any document. Its macros stay off either way.").arg(view.a.normalApp || view.a.app || "")
                                          : qsTr("In %1, like any document.").arg(view.a.normalApp || view.a.app || "") }]
                delegate: Rectangle {
                    id: choice
                    required property var modelData
                    readonly property bool on: view.once === modelData.once
                    width: parent.width
                    height: words.implicitHeight + 24
                    radius: Look.rowRadius
                    color: on ? Look.accentSoft : "transparent"
                    border.width: on ? 2 : 1
                    border.color: on ? (Look.mono ? Look.ink : view.c.accent) : view.c.cardBorder
                    activeFocusOnTab: true
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.title
                    Accessible.description: modelData.text
                    Accessible.checked: on
                    Keys.onSpacePressed: view.once = modelData.once
                    Keys.onUpPressed: view.once = true
                    Keys.onDownPressed: view.once = false
                    Rectangle {   // keyboard focus
                        visible: choice.activeFocus
                        anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3
                        color: "transparent"; border.width: 2; border.color: view.c.accent
                    }
                    Rectangle {
                        x: 14; y: 13; width: 18; height: 18; radius: 9
                        color: choice.on ? (Look.mono ? Look.paper : "#FFFFFF") : view.c.fieldBg
                        border.width: choice.on ? 6 : 1.5
                        border.color: Look.mono ? Look.ink : choice.on ? view.c.accent : view.c.fieldBorder
                    }
                    Column {
                        id: words
                        x: 44; y: 12
                        width: parent.width - 58
                        spacing: 3
                        Row {
                            spacing: 8
                            Text { text: choice.modelData.title; color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
                            Item {
                                visible: choice.modelData.once
                                anchors.verticalCenter: parent.verticalCenter
                                width: tag.implicitWidth + 14; height: 18
                                DashedBox { anchors.fill: parent; radius: Look.pillRadius }
                                Text { id: tag; anchors.centerIn: parent; text: qsTr("Suggested"); color: Look.onceInk; font.family: view.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                            }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: choice.modelData.text
                            lineHeight: 1.12
                            color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                    }
                    MouseArea { anchors.fill: parent; onClicked: view.once = choice.modelData.once; onDoubleClicked: { view.once = choice.modelData.once; view.go() } }
                }
            }
        }

        Text {
            visible: Once.problem !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: Once.problem
            textFormat: Text.PlainText
            color: view.c.bad; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        }

        Item {
            width: parent.width
            height: Math.max(32, why.implicitHeight)
            Text {
                id: why
                anchors { left: parent.left; right: buttons.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                wrapMode: Text.Wrap
                textFormat: Text.StyledText
                text: (view.a.why === "link" ? qsTr("Asked for links from new senders")
                     : view.a.why === "macros" ? qsTr("Asked for documents with macros")
                     : qsTr("Asked for attachments from new senders"))
                      + " · <a href=\"settings\">" + qsTr("Security Center") + "</a>"
                linkColor: Look.onceInk
                onLinkActivated: Once.openSettings()
                color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
                HoverHandler { cursorShape: why.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
            }
            Row {
                id: buttons
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: 8
                PushButton { height: 32; padding: 16; text: qsTr("Cancel"); onClicked: view.closeRequested() }
                PushButton { height: 32; padding: 16; primary: true; text: view.once ? qsTr("Open just this once") : qsTr("Open normally"); property string command: !visible ? "" : view.once ? "openOnce" : "openNormally"; onClicked: view.go() }
            }
        }
    }
}
