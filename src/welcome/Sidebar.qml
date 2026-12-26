import QtQuick
import Zirah.Ui
import Zirah.Welcome
import "AiPaint.js" as AiPaint

// The steps down the side, as Install Zirah draws them: the mark, the ten
// steps numbered (a tick once done, what was chosen under each; the web
// browser's and the AI assistant's tagged NEW), and this computer's disk at
// the foot. Installed from the USB stick, Language & region is ticked: it
// came with Zirah (Welcome.carried).
Item {
    id: side
    property var host
    readonly property var t: Theme.t
    readonly property color sideText: t.sideText
    readonly property color sideMuted: t.sideMuted
    readonly property int at: host ? host.stepNumber : 1
    readonly property int reached: host ? host.reached : 1
    readonly property bool solidSel: Look.gel || Look.classic || Look.mono
    readonly property color selBg: Look.mono ? Look.ink : Look.glassDark ? Qt.rgba(1, 1, 1, 0.12) : t.selBg
    readonly property color selFg: Look.mono ? Look.paper : solidSel ? t.selText : sideText

    readonly property var rows: {
        const h = side.host
        if (!h) return []
        const done = (n) => side.reached > n && side.at !== n
        const enc = h.encrypted
        return [
            { n: 1, step: "welcome", label: qsTr("Welcome"), sub: h.fromStick ? qsTr("About a minute") : qsTr("About two minutes") },
            { n: 2, step: "region", label: qsTr("Language & region"), carried: h.fromStick,
              sub: h.fromStick && side.at !== 2 ? qsTr("From the USB stick")
                 : done(2) ? [h.languageName.replace(/ \(.*\)$/, ""), h.keyboard.toUpperCase(), h.zoneName].join(" · ") : qsTr("Language, keyboard, time zone") },
            { n: 3, step: "account", label: qsTr("Your account"),
              sub: done(3) && h.fullName.trim() !== "" ? qsTr("%1, administrator").arg(h.fullName.trim()) : qsTr("Your name and password") },
            { n: 4, step: "security", label: qsTr("Security level"),
              sub: done(4) ? (h.level === "strict" ? (enc ? qsTr("Strict, with a PIN") : qsTr("Strict")) : qsTr("Standard")) : qsTr("Standard or Strict") },
            { n: 5, step: "key", label: qsTr("Recovery key"),
              sub: !enc ? (Welcome.facts.mac === true ? qsTr("Not needed on a Mac") : qsTr("Not needed: disk not encrypted")) : h.keyKept ? qsTr("Kept safe")
                 : h.needsPassword ? qsTr("If the password is forgotten") : qsTr("For when the chip can’t unlock") },
            { n: 6, step: "look", label: qsTr("Look"), sub: done(6) ? Theme.displayName(h.theme, h.dark) : qsTr("Theme, light or dark") },
            { n: 7, step: "browser", label: qsTr("Web browser"), isNew: true,
              sub: done(7) ? h.browserName + (h.browser !== "firefox" ? qsTr(" · after setup") : "") : qsTr("Firefox, or another") },
            { n: 8, step: "privacy", label: qsTr("Privacy"),
              sub: done(8) ? (h.camera === false || h.mic === false ? qsTr("Nothing sent · camera or mic off") : qsTr("Nothing sent")) : qsTr("What leaves this computer") },
            { n: 9, step: "updates", label: qsTr("Updates"), isNew: true,
              sub: done(9) ? (h.updates === "ask" ? qsTr("Ask me first") : h.updates === "manual" ? qsTr("Only when I check") : qsTr("By themselves"))
                           : qsTr("How new versions come") },
            { n: 10, step: "ai", label: qsTr("Professor"), isNew: true,
              sub: done(10) ? (h.aiOn && h.aiModelName ? qsTr("On · %1").arg(h.aiModelName) : qsTr("Off")) : qsTr("Off unless you turn it on") },
            { n: 11, step: "done", label: qsTr("Done"), sub: qsTr("Start using Zirah") }
        ]
    }

    // The mark and the name
    Row {
        id: head
        x: 16; y: 18
        spacing: 11
        MarkPic { size: 40 }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text { text: qsTr("Zirah"); color: side.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
            Text { text: qsTr("First start"); color: side.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(12) }
        }
    }

    component StepRow: Rectangle {
        id: row
        property bool now: false
        property bool done: false
        property string number: ""
        property string label: ""
        property string sub: ""
        property bool isNew: false
        property bool canOpen: false
        signal opened()
        width: parent ? parent.width : 0
        // From where the letters really reach (Urdu's, in rows of 47, ran
        // into the next step's, 27 Dec 2026): Nastaliq's tall letters go far
        // above the line its font gives (TextMetrics' tight box sees them).
        // The name and the line under it stand on baselines that keep their
        // letters apart, never closer than the Latin layout this list always had.
        FontMetrics { id: nameFont; font: nameText.font }
        FontMetrics { id: subFont; font: subText.font }
        TextMetrics { id: nameInk; font: nameText.font; text: row.label }
        TextMetrics { id: subInk; font: subText.font; text: row.sub }
        readonly property real nameBase: Math.max(8 + nameFont.ascent, 3 - nameInk.tightBoundingRect.top)
        readonly property real subBase: nameBase + Math.max(Math.ceil(nameFont.height) - nameFont.ascent + 1 + subFont.ascent,
                                                            nameInk.tightBoundingRect.bottom + 2 - subInk.tightBoundingRect.top)
        height: Math.max(47, Math.ceil(subBase + Math.max(subFont.descent + 4, subInk.tightBoundingRect.bottom + 3)))
        radius: Look.k.rowR
        color: now ? side.selBg : (mouse.containsMouse && canOpen ? Theme.t.sideHover : "transparent")
        gradient: now && Look.gel && Theme.t.selGrad.length === 2 && !Look.dk ? selGradient : null
        Gradient {
            id: selGradient
            GradientStop { position: 0; color: Theme.t.selGrad[0] || "transparent" }
            GradientStop { position: 1; color: Theme.t.selGrad[1] || "transparent" }
        }
        Accessible.role: Accessible.ListItem
        Accessible.name: label + ", " + sub
        Rectangle {
            x: 9; y: Math.round(row.nameBase - nameFont.ascent + 1)   // (level with the name: 9 in Latin letters)
            width: 22; height: 22
            radius: Look.square ? 0 : 11
            color: row.done ? Look.tone.ok.fill : row.now ? (Look.mono ? Look.paper : Look.k.accFill) : "transparent"
            border.width: row.done ? 0 : row.now ? (Look.mono ? 1.5 : 0) : 1.5
            border.color: row.now ? Look.paper : Look.mono ? Look.ink : Look.dk ? Qt.rgba(1, 1, 1, 0.4) : Look.classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
            Text {
                visible: !row.done
                anchors.centerIn: parent
                text: row.number
                color: row.now ? (Look.mono ? Look.ink : "#FFFFFF") : side.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold
            }
            PathIcon {
                visible: row.done
                anchors.centerIn: parent
                size: 13; lineWidth: 3
                path: "M5 12.5l4.5 4.5L19 7.5"
                color: Look.mono ? Look.paper : "#FFFFFF"
            }
        }
        Row {
            x: 42; y: Math.round(row.nameBase - nameText.baselineOffset)
            spacing: 7
            Text {
                id: nameText
                // long one-word names in some languages: shrink a little to fit
                width: Math.min(implicitWidth, row.width - 50 - (row.isNew ? 50 : 0))
                elide: Text.ElideRight
                fontSizeMode: Text.HorizontalFit; minimumPixelSize: Theme.fs(11)
                text: row.label
                color: row.now ? side.selFg : side.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: row.now ? Font.DemiBold : Font.Medium
            }
            // A step new in this version
            Rectangle {
                visible: row.isNew
                anchors.verticalCenter: parent.verticalCenter
                width: newText.implicitWidth + 10; height: 15
                radius: Look.square ? 0 : 7.5
                readonly property var aiLook: AiPaint.ai(Theme.t, Theme.c)
                // On the chosen row's solid colour: white, so it still shows
                color: Look.mono ? Look.ink : row.now && side.solidSel ? "#FFFFFF" : aiLook.soft
                border.width: Look.mono ? (row.now ? 1 : 0) : 1
                border.color: Look.mono ? Look.paper : aiLook.line
                Text { id: newText; anchors.centerIn: parent; text: qsTr("NEW"); color: Look.mono ? Look.paper : parent.aiLook.ink; font.family: side.t.font; font.pixelSize: Theme.fs(9); font.weight: Font.Bold; font.letterSpacing: 0.4 }
            }
        }
        Text {
            id: subText
            x: 42; y: Math.round(row.subBase - baselineOffset)
            width: row.width - 50
            elide: Text.ElideRight
            text: row.sub
            color: row.now && side.solidSel ? side.selFg : side.sideMuted
            font.family: side.t.font; font.pixelSize: Theme.fs(11)
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: row.canOpen && !row.now
            cursorShape: row.canOpen ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: row.opened()
        }
    }

    // The steps, between the mark and the disk card. When they don't all fit
    // (Urdu's letters in the first-start window, Larger text) they scroll:
    // only whole steps show, none cut at the foot, and the step you're on is
    // kept in view
    Flickable {
        id: stepScroll
        readonly property real room: Math.max(0, diskCard.y - 8 - y)
        // (below the mark's words, which in Urdu with Larger text are taller than the mark)
        y: head.y + Math.max(40 + 18, head.height + 4)
        width: parent.width
        height: {
            if (contentHeight <= room) return room
            let h = 0
            for (let i = 0; i < stepRows.count; ++i) {
                const r = stepRows.itemAt(i)
                if (!r || r.y < contentY - 0.5) continue
                const foot = r.y + r.height - contentY
                if (foot > room) break
                h = foot
            }
            return h > 0 ? h : room
        }
        clip: true
        contentHeight: steps.height
        interactive: contentHeight > room
        boundsBehavior: Flickable.StopAtBounds
        function showCurrent() {
            const r = stepRows.itemAt(side.at - 1)
            // (no room yet while the window is laid out: from the top)
            if (!r || room <= 0 || contentHeight <= room) { contentY = 0; return }
            if (r.y >= contentY - 0.5 && r.y + r.height <= contentY + room) return   // in view
            // From the first whole step that leaves room for the one you're on
            let y = r.y
            for (let i = side.at - 2; i >= 0; --i) {
                const q = stepRows.itemAt(i)
                if (!q || r.y + r.height - q.y > room) break
                y = q.y
            }
            contentY = y
        }
        onRoomChanged: Qt.callLater(showCurrent)
        onContentHeightChanged: Qt.callLater(showCurrent)
        Connections { target: side; function onAtChanged() { Qt.callLater(stepScroll.showCurrent) } }

        Column {
            id: steps
            x: 10
            width: stepScroll.width - 20
            spacing: 2
            Repeater {
                id: stepRows
                model: side.rows
                delegate: StepRow {
                    required property var modelData
                    number: String(modelData.n)
                    label: modelData.label
                    sub: modelData.sub
                    isNew: modelData.isNew === true
                    now: side.at === modelData.n
                    done: (side.reached > modelData.n || modelData.carried === true) && side.at !== modelData.n
                    canOpen: side.host && side.host.canGoTo(modelData.step)
                    onOpened: side.host.go(modelData.step)
                }
            }
        }
    }
    ScrollBar {
        flickable: stepScroll
        anchors.right: parent.right; anchors.rightMargin: 1
        y: stepScroll.y + 2; height: stepScroll.room - 4
    }

    // This computer's disk: what the PIN and the recovery key are for. In
    // Zirah for Mac it's a file on the Mac, which FileVault locks (as the
    // shell's security panel says), never the USB stick
    Rectangle {
        id: diskCard
        x: 10
        anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        width: parent.width - 20
        height: 53
        radius: Look.k.ir
        readonly property var disk: Welcome.disk
        readonly property bool onMac: Welcome.facts.mac === true
        readonly property bool vault: onMac && Welcome.mac.fileVault === true
        color: Look.mono ? Look.paper : Look.glassDark ? Qt.rgba(1, 1, 1, 0.06) : Look.classic ? Theme.t.cardBg : Look.dk ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(1, 1, 1, 0.7)
        border.width: 1
        border.color: Look.mono ? Look.ink : Look.classic ? Theme.t.cardBorder : Look.dk ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)
        Rectangle { visible: Look.classic; x: 1; y: 1; width: parent.width - 2; height: 1; color: Theme.t.bevelLight }
        Rectangle { visible: Look.classic; x: 1; y: 1; width: 1; height: parent.height - 2; color: Theme.t.bevelLight }
        IconBox {
            x: 10; anchors.verticalCenter: parent.verticalCenter
            width: 32; height: 32
            iconSize: 17
            readonly property var tone: diskCard.disk.encrypted || diskCard.vault ? Look.tone.ok : Look.tone.none
            color: tone.soft
            ink: tone.ink
            path: diskCard.disk.encrypted || diskCard.vault ? "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z M12 15v2"
                                        : "M7 11V8a5 5 0 0 1 9.6-2 M5 11h14v10H5z M12 15v2"
        }
        Column {
            x: 52; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 60
            spacing: 1
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: !diskCard.disk.known ? qsTr("Disk not checked") : diskCard.disk.encrypted ? qsTr("Disk encrypted")
                    : diskCard.vault ? qsTr("Locked by FileVault") : qsTr("Disk not encrypted")
                color: side.sideText
                font.family: side.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                readonly property var d: diskCard.disk
                readonly property string version: Welcome.facts.version ? qsTr("Zirah %1").arg(Welcome.facts.version) : ""
                text: !d.known ? (d.error || qsTr("Couldn’t ask"))
                    : [d.encrypted ? (d.tpm ? qsTr("Security chip") : qsTr("No security chip"))
                                   : diskCard.onMac ? (Welcome.mac.fileVault === false ? qsTr("Turn on FileVault on your Mac") : qsTr("On your Mac"))
                                   : Welcome.facts.development ? qsTr("A development build") : qsTr("From the USB stick"), version].filter(s => s !== "").join(" · ")
                color: side.sideMuted
                font.family: side.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }
}
