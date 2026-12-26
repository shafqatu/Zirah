import QtQuick
import Zirah.Ui
import Zirah.WidgetHost

// "Add “Cricket scores”?" (the canvas board WidgetsPlugins, step "Adding
// one"): a widget file someone shared, before anything of it is added. What
// it reads on this computer, where it goes online, where it shows, and that
// it runs walled off. Only "Add widget" unpacks it; what it says here is what
// it gets (host.cpp confirmAdd). A file that isn't one says so. A widget that
// asks for keys (0.9.7, the board WidgetKeys) has a paste field for each:
// the keys go into the keyring, never into the widget or its file.
Item {
    id: add
    readonly property var t: Theme.t
    readonly property var c: Host.card
    readonly property bool failed: c.error !== undefined
    readonly property bool mono: t.style === "mono"
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property bool square: t.popRadius === 0
    readonly property color accent: t.accent
    readonly property var keys: failed ? [] : (c.keys || [])
    // Every key field has a key in it
    property int filled: 0
    function countFilled() {
        let n = 0
        for (let i = 0; i < keyFields.count; ++i) {
            const f = keyFields.itemAt(i)
            if (f && Host.isKey(f.text)) ++n
        }
        filled = n
    }
    function pasted() {
        const out = []
        for (let i = 0; i < keyFields.count; ++i) out.push(keyFields.itemAt(i) ? keyFields.itemAt(i).text : "")
        return out
    }
    onCChanged: filled = 0
    width: 400
    height: body.implicitHeight + 36
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    MouseArea { anchors.fill: parent }   // (clicks stay on the card)
    Keys.onEscapePressed: Host.cancelAdd()

    // In words, what it may read
    function readsWords(list) {
        if (!list || list.length === 0) return qsTr("Nothing")
        const words = { battery: qsTr("The battery"), computer: qsTr("The processor and memory use"),
                        weather: qsTr("Zirah’s weather for your place"), calendar: qsTr("Your calendar’s next events") }
        return list.map(r => words[r] || r).join(Qt.locale().textDirection === Qt.RightToLeft ? "، " : ", ")
    }
    function onlineWords(list) {
        if (!list || list.length === 0) return qsTr("Never")
        return qsTr("Only to %1").arg(list.map(h => "\u2066" + h + "\u2069").join(", "))
    }
    readonly property var rows: failed ? [] : [
        { d: "M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z", k: qsTr("Reads on this computer"), v: readsWords(c.reads) },
        { d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3.5 12h17 M12 3c2.5 2.6 3.6 5.7 3.6 9s-1.1 6.4-3.6 9c-2.5-2.6-3.6-5.7-3.6-9s1.1-6.4 3.6-9z",
          k: qsTr("Goes online"), v: onlineWords(c.online) },
        { d: "M4 5h16v14H4z M4 9h16", k: qsTr("Shows"),
          v: c.bar ? qsTr("On the desktop, in the widgets sheet and on the top bar") : qsTr("On the desktop and in the widgets sheet") },
        { d: "M12 3l7 3v5.5c0 4.4-3 8.1-7 9.5-4-1.4-7-5.1-7-9.5V6z", k: qsTr("Runs"),
          v: qsTr("Walled off: it can’t see your files, your windows or what you type") }
    ]

    Rectangle {
        visible: !add.square
        anchors.fill: parent; anchors.topMargin: 10; anchors.bottomMargin: -10
        radius: frame.radius + 4
        color: Qt.rgba(0, 0, 0, add.t.dark ? 0.4 : 0.2)
    }
    Rectangle {
        visible: add.square
        x: add.mono ? 3 : 2; y: x; width: parent.width; height: parent.height
        color: add.mono ? "#000000" : add.t.popBorder
    }
    Rectangle {
        id: frame
        anchors.fill: parent
        radius: add.square ? 0 : Math.max(add.t.popRadius, 14)
        color: add.t.popSolid
        border.width: add.t.style === "unix" ? 2 : 1
        // (a light look's own border is white: over the white sheet the card's top would melt into it)
        border.color: add.t.dark || add.square ? add.t.popBorder : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.16)
    }

    Column {
        id: body
        x: 18; y: 18
        width: parent.width - 36
        spacing: 12

        Row {
            width: parent.width
            spacing: 12
            Rectangle {
                width: 46; height: 46
                radius: add.square ? 0 : 12
                gradient: add.mono || add.classic || add.failed ? null : green
                color: add.mono ? "#FFFFFF" : add.failed ? add.t.danger : "#2F7D32"
                border.width: add.mono || add.classic ? 1 : 0
                border.color: "#000000"
                Gradient {
                    id: green
                    GradientStop { position: 0; color: "#4ADE80" }
                    GradientStop { position: 1; color: "#15803D" }
                }
                PathIcon {
                    anchors.centerIn: parent
                    path: add.failed ? "M12 8v5 M12 16.5h.01 M10.3 3.9L2 18a2 2 0 0 0 1.7 3h16.6a2 2 0 0 0 1.7-3L13.7 3.9a2 2 0 0 0-3.4 0z"
                                     : "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M16.5 13v7 M13 16.5h7"
                    size: 28
                    color: add.mono ? "#000000" : "#FFFFFF"
                }
            }
            Column {
                width: parent.width - 58
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    text: add.failed ? qsTr("This can’t be added") : qsTr("Add “%1”?").arg("\u2068" + (add.c.title || "") + "\u2069")
                    color: add.t.text
                    font.family: add.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                    wrapMode: Text.Wrap
                }
                Text {
                    width: parent.width
                    text: add.failed ? (add.c.error || "")
                                     : qsTr("From the file %1 · not from Zirah").arg("\u2066" + (add.c.file || "") + "\u2069")
                    color: add.t.muted
                    font.family: add.t.font; font.pixelSize: Theme.fs(11.5)
                    wrapMode: Text.Wrap
                }
            }
        }

        // What it may do
        Rectangle {
            visible: !add.failed
            width: parent.width
            height: list.implicitHeight
            radius: add.square ? 0 : 10
            color: Theme.c.card
            border.width: 1
            border.color: add.mono ? "#000000" : add.t.cardBorder
            Column {
                id: list
                width: parent.width
                Repeater {
                    model: add.rows
                    delegate: Item {
                        required property var modelData
                        required property int index
                        width: list.width
                        height: words.implicitHeight + 20
                        Rectangle { visible: index > 0; width: parent.width; height: 1; color: add.mono ? "#000000" : add.t.divider }
                        PathIcon {
                            x: 12; y: 12
                            path: modelData.d
                            size: 17
                            color: add.mono ? "#000000" : add.accent
                        }
                        Column {
                            id: words
                            x: 39; y: 10
                            width: parent.width - 51
                            spacing: 1
                            Text {
                                width: parent.width
                                text: modelData.k
                                color: add.t.muted
                                font.family: add.t.font; font.pixelSize: Theme.fs(11.5)
                                wrapMode: Text.Wrap
                            }
                            Text {
                                width: parent.width
                                text: modelData.v
                                color: add.t.text
                                font.family: add.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }
        }

        // The keys it asks for: one paste field each
        // (The boxes read Theme and Host themselves: inside this delegate
        // the card's own id came back null, QEMU 23 Dec, and every line that
        // used it was left empty)
        Repeater {
            id: keyFields
            model: add.keys
            onItemAdded: (index, item) => item.edited.connect(add.countFilled)
            delegate: Column {
                id: keyBox
                required property var modelData
                readonly property string text: field.text
                readonly property var th: Theme.t
                signal edited()
                width: parent ? parent.width : 0
                spacing: 6
                Text {
                    width: parent.width
                    text: qsTr("Needs your key for %1").arg("\u2066" + keyBox.modelData.host + "\u2069")
                    color: keyBox.th.text
                    font.family: keyBox.th.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                Text {
                    width: parent.width
                    text: (keyBox.modelData.how === 1
                           ? qsTr("“%1” asks for a key with each request. Zirah puts it in the address as “%2”.")
                           : qsTr("“%1” asks for a key with each request. Zirah sends it as “%2”."))
                          .arg("\u2068" + (Host.card.title || "") + "\u2069")
                          .arg("\u2066" + (keyBox.modelData.how === 0 ? "Authorization: Bearer" : keyBox.modelData.how === 1 ? "?\u2060" + keyBox.modelData.name : keyBox.modelData.name) + "\u2069")
                    color: keyBox.th.muted
                    font.family: keyBox.th.font; font.pixelSize: Theme.fs(11.5)
                    wrapMode: Text.Wrap
                }
                Field {
                    id: field
                    width: parent.width
                    height: 32
                    mono: true
                    placeholder: qsTr("Paste")
                    name: qsTr("Needs your key for %1").arg(keyBox.modelData.host)
                    input.echoMode: TextInput.Password
                    input.inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    onEdited: keyBox.edited()
                }
                Text {
                    width: parent.width
                    text: qsTr("Kept in your keyring. Only Zirah sends it, and only to %1: the widget itself never sees it.")
                          .arg("\u2066" + keyBox.modelData.host + "\u2069")
                    color: keyBox.th.muted
                    font.family: keyBox.th.font; font.pixelSize: Theme.fs(11)
                    wrapMode: Text.Wrap
                }
                Text {
                    visible: (keyBox.modelData.link || "") !== ""
                    text: qsTr("Get a key at %1 ↗").arg("\u2066" + (keyBox.modelData.link || "").replace(/^https:\/\//, "") + "\u2069")
                    color: keyBox.th.style === "mono" ? "#000000" : keyBox.th.accent
                    font.family: keyBox.th.font; font.pixelSize: Theme.fs(12); font.underline: linkHover.hovered
                    HoverHandler { id: linkHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: Host.openKeyLink(keyBox.modelData.link) }
                }
            }
        }

        Row {
            anchors.right: parent.right
            spacing: 8
            PushButton {
                id: cancelButton
                text: add.failed ? qsTr("Close") : qsTr("Cancel")
                onClicked: Host.cancelAdd()
                HoverHandler { id: cancelButtonHover }
                HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; text: cancelButton.text + " (Esc)" }
            }
            PushButton {
                visible: !add.failed && add.keys.length > 0
                text: qsTr("Add without a key")
                onClicked: Host.confirmAdd([])
            }
            PushButton {
                visible: !add.failed
                primary: true
                enabled: add.keys.length === 0 || add.filled === add.keys.length
                text: qsTr("Add widget")
                onClicked: Host.confirmAdd(add.keys.length > 0 ? add.pasted() : [])
            }
        }

        Text {
            visible: !add.failed && add.keys.length > 0
            width: parent.width
            text: qsTr("The key isn’t in the file: whoever shares a widget never shares their key.")
            color: add.t.muted
            font.family: add.t.font; font.pixelSize: Theme.fs(11.5)
            lineHeight: 1.2
            wrapMode: Text.Wrap
        }

        Text {
            visible: !add.failed
            width: parent.width
            text: qsTr("Remove it any time: right-click it › Remove, or Control Panel › Widgets & plugins.")
            color: add.t.muted
            font.family: add.t.font; font.pixelSize: Theme.fs(11.5)
            lineHeight: 1.2
            wrapMode: Text.Wrap
        }
    }
}
