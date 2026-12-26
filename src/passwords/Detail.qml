import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Passwords
import "Icons.js" as Icons

// The selected item: its title and when it changed, the fields (user name,
// password hidden until Show, the verification code with its countdown,
// websites, notes), what the on-device check found, and a line on how
// showing and filling work.
Item {
    id: pane
    signal action(string id)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var d: Passwords.detail
    readonly property bool has: d.id !== undefined
    readonly property var code: has ? Passwords.codes[d.id] : undefined
    readonly property bool shown: Passwords.revealed !== ""
    readonly property color warnInk: c.warn
    readonly property color okInk: c.ok
    readonly property bool passkey: d.kind === "passkey"

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        visible: pane.has
        contentWidth: width
        contentHeight: column.implicitHeight + 44
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
            }
        }

        Column {
            id: column
            x: 28; y: 22
            width: flick.width - 56
            spacing: 14

            // ---- a passkey: the card, what it is, and Delete ----
            PasskeyCard {
                visible: pane.passkey
                width: parent.width
            }
            Row {
                visible: pane.passkey && (pane.d.buttons || []).length > 0
                spacing: 8
                Repeater {
                    model: pane.passkey ? (pane.d.buttons || []) : []
                    delegate: PushButton {
                        id: passkeyButton
                        required property var modelData
                        readonly property string command: modelData.id === "purge" ? "delete" : modelData.id
                        text: modelData.label
                        primary: modelData.primary
                        onClicked: pane.action(modelData.id)
                        // Delete now: its key (Del)
                        HoverHandler { id: passkeyHover }
                        HoverTip { target: passkeyButton; hovered: passkeyHover.hovered && passkeyButton.command === "delete"; command: passkeyButton.command; text: passkeyButton.text }
                    }
                }
            }
            Rectangle {
                visible: pane.passkey
                width: parent.width
                height: factsColumn.implicitHeight - 1
                radius: pane.c.radius
                color: pane.c.card
                border.width: 1; border.color: pane.c.cardBorder
                clip: true
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Details")
                Column {
                    id: factsColumn
                    width: parent.width
                    Repeater {
                        model: pane.passkey ? (pane.d.facts || []) : []
                        delegate: Item {
                            id: factRow
                            required property var modelData
                            width: factsColumn.width
                            height: Math.max(46, factValue.implicitHeight + 20)
                            Accessible.role: Accessible.StaticText
                            Accessible.name: modelData.label + ": " + modelData.value
                            Text {
                                x: 16; width: 140
                                anchors.verticalCenter: parent.verticalCenter
                                elide: Text.ElideRight
                                text: factRow.modelData.label
                                color: pane.c.muted
                                font.family: pane.t.font; font.pixelSize: Theme.fs(13)
                            }
                            Column {
                                id: factValue
                                x: 168; width: parent.width - x - 16
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                Text {
                                    width: parent.width; wrapMode: Text.Wrap
                                    text: factRow.modelData.value
                                    color: pane.c.text
                                    font.family: pane.t.font; font.pixelSize: Theme.fs(13)
                                }
                                Text {
                                    visible: (factRow.modelData.sub || "") !== ""
                                    width: parent.width; wrapMode: Text.Wrap
                                    text: factRow.modelData.sub || ""
                                    color: pane.c.muted
                                    font.family: pane.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                            }
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: pane.c.divider }
                        }
                    }
                }
            }
            // Deleting: the site keeps its lock until it's removed there too
            Item {
                visible: pane.passkey && !pane.d.deleted
                width: parent.width
                height: Math.max(deleteNote.implicitHeight, 30)
                Text {
                    id: deleteNote
                    anchors.left: parent.left; anchors.right: passkeyButtons.left; anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    wrapMode: Text.Wrap
                    text: pane.d.deleteNote || ""
                    color: pane.c.muted
                    font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                    lineHeight: 1.15
                }
                Row {
                    id: passkeyButtons
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    PushButton { property string command: "site"; text: qsTr("Go to the site"); onClicked: pane.action("site") }
                    PushButton {
                        id: deletePasskey
                        property string command: "delete"
                        text: qsTr("Delete…"); danger: true; onClicked: pane.action("deletePasskey")
                        // (its key: Del)
                        HoverHandler { id: deletePasskeyHover }
                        HoverTip { target: deletePasskey; hovered: deletePasskeyHover.hovered; command: deletePasskey.command; text: deletePasskey.text }
                    }
                }
            }

            // Title, when it changed, Edit
            Item {
                visible: !pane.passkey
                width: parent.width
                height: Math.max(56, headText.implicitHeight)
                SiteTile {
                    id: bigTile
                    size: 56
                    cornerRadius: pane.c.radius
                    letter: pane.d.letter || ""
                    tint: pane.d.color || "#2563EB"
                }
                Column {
                    id: headText
                    anchors.left: bigTile.right; anchors.leftMargin: 14
                    anchors.right: headButtons.left; anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: pane.d.title || ""
                        color: pane.c.text
                        font.family: pane.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: pane.d.line || ""
                        color: pane.c.muted
                        font.family: pane.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
                Row {
                    id: headButtons
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Repeater {
                        model: pane.d.buttons || []
                        delegate: PushButton {
                            id: itemButton
                            required property var modelData
                            readonly property string command: modelData.id === "purge" ? "delete" : modelData.id
                            text: modelData.label
                            primary: modelData.primary
                            onClicked: pane.action(modelData.id)
                            // Edit and Delete now: their keys (Ctrl+E, Del)
                            HoverHandler { id: itemHover }
                            HoverTip { target: itemButton; hovered: itemHover.hovered && (itemButton.command === "edit" || itemButton.command === "delete"); command: itemButton.command; text: itemButton.text }
                        }
                    }
                }
            }

            // The fields
            Rectangle {
                visible: !pane.passkey
                width: parent.width
                height: fields.implicitHeight - 1   // the last row's divider falls outside
                radius: pane.c.radius
                color: pane.c.card
                border.width: 1; border.color: pane.c.cardBorder
                clip: true
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Details")
                Column {
                    id: fields
                    width: parent.width

                    FieldRow {
                        visible: pane.d.kind !== "note"
                        label: qsTr("User name")
                        value: pane.d.username || ""
                        placeholder: qsTr("None")
                        Row {
                            visible: !pane.d.deleted && (pane.d.username || "") !== ""
                            spacing: 6
                            SmallButton { command: "copyUsername"; text: qsTr("Copy"); onClicked: pane.action(command) }
                        }
                    }
                    FieldRow {
                        visible: !!pane.d.hasPassword && !pane.d.deleted
                        label: qsTr("Password")
                        value: pane.shown ? Passwords.revealed : "••••••••••••••••"
                        mono: true
                        selectable: pane.shown
                        Row {
                            spacing: 6
                            SmallButton { command: "reveal"; text: pane.shown ? qsTr("Hide") : qsTr("Show"); onClicked: pane.action(command) }
                            SmallButton { command: "copyPassword"; keyTip: true; text: qsTr("Copy"); onClicked: pane.action(command) }
                        }
                    }
                    FieldRow {
                        visible: !!pane.d.hasCode && !pane.d.deleted
                        label: qsTr("Verification code")
                        value: pane.code ? pane.code.code : "··· ···"
                        mono: true
                        big: true
                        Row {
                            spacing: 10
                            CodeRing {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: !!pane.code
                                secondsLeft: pane.code ? pane.code.secondsLeft : 0
                                period: pane.code ? pane.code.period : 30
                            }
                            SmallButton { anchors.verticalCenter: parent.verticalCenter; command: "copyCode"; text: qsTr("Copy"); onClicked: pane.action(command) }
                        }
                    }
                    FieldRow {
                        visible: (pane.d.sites || []).length > 0
                        label: (pane.d.sites || []).length > 1 ? qsTr("Websites") : qsTr("Website")
                        value: (pane.d.sites || []).join(", ")
                    }
                    FieldRow {
                        visible: !!pane.d.hasNotes && !pane.d.deleted
                        label: qsTr("Notes")
                        value: Passwords.notesLoaded ? Passwords.notes : "…"
                        wrap: true
                        selectable: Passwords.notesLoaded
                    }
                }
            }

            // What the check found
            Rectangle {
                id: noteCard
                visible: !pane.passkey || !!pane.d.deleted
                readonly property var n: pane.d.note || ({})
                readonly property string tone: n.tone || "ok"
                width: parent.width
                height: noteColumn.implicitHeight + 24
                radius: pane.c.radius
                color: tone === "info" ? pane.c.card : (pane.c.mono ? Theme.t.cBg : (tone === "warn" ? Qt.rgba(217 / 255, 119 / 255, 6 / 255, 0.09) : Qt.rgba(22 / 255, 163 / 255, 74 / 255, 0.08)))
                border.width: tone === "warn" && pane.c.mono ? 2 : 1
                border.color: tone === "info" ? pane.c.cardBorder : (pane.c.mono ? Theme.t.cText : (tone === "warn" ? Qt.rgba(217 / 255, 119 / 255, 6 / 255, 0.35) : Qt.rgba(22 / 255, 163 / 255, 74 / 255, 0.3)))
                Accessible.role: Accessible.StaticText
                Accessible.name: (n.title || "") + ". " + (n.text || "")
                PathIcon {
                    x: 14; y: 13
                    size: 18; lineWidth: 2
                    path: noteCard.tone === "warn" ? Icons.warn : (noteCard.tone === "info" ? Icons.info : Icons.check)
                    color: noteCard.tone === "warn" ? pane.warnInk : (noteCard.tone === "info" ? pane.c.muted : pane.okInk)
                }
                Column {
                    id: noteColumn
                    x: 44; y: 12
                    width: parent.width - x - 14
                    spacing: 4
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: noteCard.n.title || ""
                        color: pane.c.text
                        font.family: pane.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: noteCard.n.text || ""
                        color: pane.c.text
                        font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                        lineHeight: 1.2
                    }
                    Row {
                        visible: (noteCard.n.actions || []).length > 0
                        topPadding: 4
                        spacing: 8
                        Repeater {
                            model: noteCard.n.actions || []
                            delegate: PushButton {
                                required property var modelData
                                readonly property string command: modelData.id
                                text: modelData.label
                                fontSize: 12; padding: 12; implicitHeight: 28
                                onClicked: pane.action(modelData.id)
                            }
                        }
                    }
                }
            }

            Text {
                visible: text !== "" && !pane.passkey
                width: parent.width
                wrapMode: Text.Wrap
                text: pane.d.foot || ""
                color: pane.c.muted
                font.family: pane.t.font; font.pixelSize: Theme.fs(12)
                lineHeight: 1.2
            }
        }
    }
    ScrollBar {
        flickable: flick
        anchors.right: parent.right; anchors.rightMargin: 2
        y: 2; height: parent.height - 4
    }

    // Nothing selected (an empty group)
    Column {
        visible: !pane.has
        anchors.centerIn: parent
        width: Math.min(380, parent.width - 60)
        spacing: 10
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 56; height: 56
            radius: pane.c.square ? 0 : 28
            color: pane.c.mono ? Theme.t.cBg : (Passwords.group === "wifi" ? "#0891B2" : pane.c.accent)
            border.width: pane.c.mono ? 1 : 0; border.color: Theme.t.cText
            opacity: Passwords.group === "wifi" || pane.c.mono ? 1 : 0.9
            PathIcon {
                anchors.centerIn: parent
                size: 28; lineWidth: 1.8
                path: Passwords.group === "wifi" ? Icons.wifi : (Passwords.group === "security" ? Icons.shield
                      : Passwords.group === "passkeys" ? Icons.passkey : Icons.key)
                color: pane.c.mono ? Theme.t.cText : "#FFFFFF"
            }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: Passwords.group === "wifi" ? qsTr("Wi-Fi passwords are kept with your networks")
                  : Passwords.group === "security" && Passwords.search === "" ? qsTr("Your passwords look fine")
                  : qsTr("Nothing selected")
            color: pane.c.text
            font.family: pane.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: Passwords.group === "wifi"
                  ? qsTr("This computer remembers the password of each network you join. To see your saved networks or forget one, open Control Panel, then Network.")
                  : Passwords.group === "security" && Passwords.search === ""
                  ? qsTr("None is weak or used twice. The check runs on this computer; nothing is sent anywhere.")
                  : Passwords.group === "passkeys" ? qsTr("Pick a passkey in the list to see it here.")
                  : qsTr("Pick a password in the list to see it here.")
            color: pane.c.muted
            font.family: pane.t.font; font.pixelSize: Theme.fs(13)
            lineHeight: 1.2
        }
    }

    // ---- pieces ---------------------------------------------------------------------------------
    component SmallButton: PushButton {
        id: small
        property string command: ""        // its command in Main.qml's list (run through `action`)
        property bool keyTip: false        // a tip all the same, for its key (Copy Password, Ctrl+Shift+C)
        fontSize: 12; padding: 10; implicitHeight: 26
        HoverHandler { id: smallHover }
        HoverTip { target: small; hovered: small.keyTip && smallHover.hovered; command: small.command; text: small.text }
    }

    component FieldRow: Item {
        id: fr
        property string label: ""
        property string value: ""
        property string placeholder: ""
        property bool mono: false
        property bool big: false
        property bool wrap: false
        property bool selectable: false
        default property alias trailing: trailingRow.data
        width: parent ? parent.width : 0
        height: visible ? Math.max(46, valueText.implicitHeight + 16) : 0
        Accessible.role: Accessible.StaticText
        Accessible.name: label + ": " + (mono && value.indexOf("•") === 0 ? qsTr("hidden") : value)
        Text {
            x: 16; width: 140
            anchors.verticalCenter: fr.wrap ? undefined : parent.verticalCenter
            y: fr.wrap ? 14 : 0
            elide: Text.ElideRight
            text: fr.label
            color: pane.c.muted
            font.family: pane.t.font; font.pixelSize: Theme.fs(13)
        }
        TextEdit {
            id: valueText
            x: 168
            width: parent.width - x - 16 - (trailingRow.width > 0 ? trailingRow.width + 12 : 0)
            anchors.verticalCenter: fr.wrap ? undefined : parent.verticalCenter
            y: fr.wrap ? 14 : 0
            readOnly: true
            selectByMouse: fr.selectable
            activeFocusOnPress: fr.selectable
            wrapMode: fr.wrap ? TextEdit.Wrap : TextEdit.NoWrap
            clip: !fr.wrap
            text: fr.value !== "" ? fr.value : fr.placeholder
            color: fr.value !== "" ? pane.c.text : pane.c.muted
            selectionColor: pane.c.accent
            selectedTextColor: "#FFFFFF"
            font.family: fr.mono ? pane.t.monoFont : pane.t.font
            font.pixelSize: Theme.fs(fr.big ? 20 : 13)
            font.letterSpacing: fr.mono ? 1 : 0
        }
        Row {
            id: trailingRow
            anchors.right: parent.right; anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: pane.c.divider }
    }

    // Seconds left for a verification code, as a ring that empties
    component CodeRing: Item {
        id: ring
        property int secondsLeft: 0
        property int period: 30
        width: 26; height: 26
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("%1 seconds left").arg(secondsLeft)
        readonly property color track: pane.c.mono ? (pane.t.dark ? "#555555" : "#D4D4D4") : (pane.t.dark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.12))
        readonly property color fillColor: pane.c.mono ? Theme.t.cText : pane.c.accent
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: ring.track; strokeWidth: 4; fillColor: "transparent"
                PathAngleArc { centerX: 13; centerY: 13; radiusX: 11; radiusY: 11; startAngle: 0; sweepAngle: 360 }
            }
            ShapePath {
                strokeColor: ring.fillColor; strokeWidth: 4; fillColor: "transparent"; capStyle: ShapePath.FlatCap
                PathAngleArc { centerX: 13; centerY: 13; radiusX: 11; radiusY: 11; startAngle: -90
                               sweepAngle: 360 * Math.max(0, Math.min(1, ring.secondsLeft / Math.max(1, ring.period))) }
            }
        }
        Text {
            anchors.centerIn: parent
            text: ring.secondsLeft
            color: pane.c.text
            font.family: pane.t.font; font.pixelSize: 11
        }
    }

    // A passkey's card, as on the board: deep indigo, the site's tile, who it
    // signs in, and where the key lives; the key's outline behind
    component PasskeyCard: Rectangle {
        id: pc
        readonly property string style: pane.t.style
        function mix(a, b, amount) {
            function p(h) { return [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16)) }
            const x = p(a), y = p(b)
            return "#" + x.map((v, i) => ("0" + Math.round(v + (y[i] - v) * amount).toString(16)).slice(-2)).join("")
        }
        readonly property string hue: "#4F46E5"
        readonly property color from: style === "mono" ? "#000000" : style === "unix" ? mix(hue, "#2A2D38", 0.55)
                                       : style === "gray" ? mix(hue, "#000000", 0.35) : pane.t.dark ? mix(hue, "#18181B", 0.3) : mix(hue, "#0F172A", 0.18)
        readonly property color to: style === "mono" ? "#000000" : style === "unix" ? mix(hue, "#2A2D38", 0.55)
                                     : style === "gray" ? mix(hue, "#000000", 0.35) : pane.t.dark ? mix(hue, "#18181B", 0.68) : mix(hue, "#0F172A", 0.55)
        height: Math.max(132, cardText.implicitHeight + 40)
        radius: pane.c.radius
        border.width: style === "mono" || style === "unix" || style === "gray" ? 1 : (pane.t.dark ? 1 : 0)
        border.color: pane.t.dark ? Qt.rgba(1, 1, 1, 0.14) : "#000000"
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: pc.from }
            GradientStop { position: 1; color: pc.to }
        }
        clip: true
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Passkey for %1, %2").arg(pane.d.site || "").arg(pane.d.username || "")
        // The key's outline, large and faint
        PathIcon {
            anchors.right: parent.right; anchors.rightMargin: -18
            anchors.verticalCenter: parent.verticalCenter
            size: 150; lineWidth: 1.2
            path: Icons.passkey
            color: Qt.rgba(1, 1, 1, pc.style === "mono" ? 0.3 : 0.14)
        }
        // Unix Classic: its bevel
        Item {
            visible: pc.style === "unix"
            anchors.fill: parent
            Rectangle { width: parent.width; height: 2; color: Qt.rgba(1, 1, 1, 0.3) }
            Rectangle { width: 2; height: parent.height; color: Qt.rgba(1, 1, 1, 0.3) }
            Rectangle { y: parent.height - 2; width: parent.width; height: 2; color: Qt.rgba(0, 0, 0, 0.35) }
            Rectangle { x: parent.width - 2; width: 2; height: parent.height; color: Qt.rgba(0, 0, 0, 0.35) }
        }
        Rectangle {
            id: bigTile
            x: 20; anchors.verticalCenter: parent.verticalCenter
            width: 60; height: 60
            radius: pane.c.square ? 0 : 12
            color: pc.style === "mono" ? "#FFFFFF" : (pane.d.color || "#2563EB")
            border.width: 2; border.color: pc.style === "mono" ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.35)
            Text {
                anchors.centerIn: parent
                text: pane.d.letter || ""
                color: pc.style === "mono" ? "#000000" : "#FFFFFF"
                font.family: pane.t.font; font.pixelSize: 26; font.weight: Font.Bold
            }
        }
        Column {
            id: cardText
            anchors.left: bigTile.right; anchors.leftMargin: 16
            anchors.right: parent.right; anchors.rightMargin: 40
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Text {
                text: qsTr("PASSKEY")
                color: Qt.rgba(1, 1, 1, 0.78)
                font.family: pane.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.letterSpacing: 1.2
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: pane.d.title || ""
                color: "#FFFFFF"
                font.family: pane.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Text {
                width: parent.width; elide: Text.ElideRight
                text: (pane.d.username ? pane.d.username + " · " : "") + (pane.d.site || "")
                color: Qt.rgba(1, 1, 1, 0.85)
                font.family: pane.t.font; font.pixelSize: Theme.fs(13)
            }
            Flow {
                width: parent.width
                spacing: 6
                topPadding: 4
                Repeater {
                    model: pane.d.deleted ? [pane.d.line] : (pane.d.chips || [])
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        width: chipRow.implicitWidth + 16; height: 22
                        radius: pane.c.square ? 0 : 11
                        color: pc.style === "mono" ? "transparent" : Qt.rgba(1, 1, 1, 0.16)
                        border.width: 1; border.color: pc.style === "mono" ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.24)
                        Row {
                            id: chipRow
                            anchors.centerIn: parent
                            spacing: 5
                            PathIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                size: 11; lineWidth: 2.2
                                path: index === 0 ? Icons.globe : Icons.lock
                                color: "#FFFFFF"
                                visible: !pane.d.deleted
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData
                                color: "#FFFFFF"
                                font.family: pane.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                            }
                        }
                    }
                }
            }
        }
    }
}
