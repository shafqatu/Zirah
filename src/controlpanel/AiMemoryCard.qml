import QtQuick
import Zirah.Ui
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint

// Memory for the AI (0.9.11, board AIMemory way A; the user picked it on 28 Dec
// 2026): how much of this computer's memory the professor's AI may use, as a
// slider with the models on it (✓ fits, ✕ too big), what the apps keep, and
// the rest the service says (Ai.status.memory, src/ai/aid/memshare.h).
//   1 GB to all but 2.5 GB, in 0.5 GB steps; Automatic is half and 1 GB.
//   Past ¾ the bar is amber and giving that much asks an administrator.
//   A smaller amount than the model in use needs offers a smaller model
//   here; nothing changes until the person picks.
//   It applies at once, with no restart.
// In Control Panel › Professor's Ready view (its own card) and over the list
// of models when choosing one.
Column {
    id: mc
    property var owner                          // AiPage: models, the memory in use, picking
    property var focusModel: null               // the model the words are about (in use, or picked)
    property bool onDeep: false                 // over the deep hero's colours
    spacing: 12

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ai: AiPaint.ai(t, c)
    readonly property var tone: AiPaint.tones(t, c)
    readonly property var mem: Ai.status.memory || ({})
    readonly property real total: Math.max(1, owner.memGB)
    readonly property real share: mem.shareGB || 0
    readonly property real autoGB: mem.autoGB || total / 2 + 1
    readonly property real least: mem.leastGB || 1
    readonly property real most: mem.mostGB || Math.max(least, total - 2.5)
    readonly property real warn: mem.warnGB || total * 0.75
    readonly property real step: mem.stepGB || 0.5
    readonly property bool chosenByPerson: (mem.chosenGB || 0) > 0
    readonly property real vram: (owner.gpu || {}).vramGB || 0

    // What the slider shows: the service's amount, or where it's being moved to
    property real pending: -1
    readonly property real shown: pending >= 0 ? pending : share
    // After it's let go: "" (it applied), "warn" (past ¾: an administrator) or
    // "small" (the model in use doesn't fit); target is the amount asked about
    property string asking: ""
    property real target: 0
    property bool targetAuto: false

    function fitsAt(m, gb) { return !!m && ((m.needGB || 0) <= gb + 1e-6 || (vram > 0 && (m.needGB || 0) <= vram)) }
    function snap(gb) { return Math.max(least, Math.min(most, Math.round(gb / step) * step)) }
    function gbText(gb) { return AiPaint.gb(gb) }
    readonly property var inUse: owner.inUse
    // The biggest model here that fits an amount (for "Use … with … GB")
    function smallerFor(gb) {
        let best = null
        const here = owner.here
        for (let i = 0; i < here.length; ++i) {
            const m = here[i]
            if (m.inUse || !fitsAt(m, gb)) continue
            if (!best || (m.needGB || 0) > (best.needGB || 0)) best = m
        }
        return best
    }
    // Let go: applies at once, or asks first
    function settle(gb, auto) {
        settleLater.stop()
        if (!auto && Math.abs(gb - share) < 0.01) { pending = -1; asking = ""; return }
        target = gb
        targetAuto = auto === true
        if (inUse && !fitsAt(inUse, gb)) { asking = "small"; return }
        if (!auto && gb > warn + 1e-6) { asking = "warn"; return }
        apply(gb, auto)
    }
    function apply(gb, auto) {
        asking = ""
        Ai.clearError()
        pending = auto ? autoGB : gb
        Ai.setMemory(auto ? 0 : gb)
    }
    function cancelAsk() { asking = ""; pending = -1 }
    Timer { id: settleLater; interval: 700; onTriggered: mc.settle(mc.shown, false) }
    Connections {
        target: Ai
        // Applied (or refused): the slider follows the service again
        function onChanged() { if (mc.asking === "" && mc.pending >= 0 && Ai.busy === "" && !slide.pressed && !settleLater.running) mc.pending = -1 }
        function onErrorChanged() { if (Ai.error !== "" && mc.asking === "") mc.pending = -1 }
    }

    readonly property color ink: onDeep ? "#FFFFFF" : c.text
    readonly property color muted: onDeep ? Qt.rgba(1, 1, 1, 0.72) : c.muted
    FontMetrics { id: pinFont; font.family: mc.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }

    // ---- the heading: what it is and how much -------------------------------------------
    Item {
        width: parent.width
        height: Math.max(head.implicitHeight, bigNumber.implicitHeight)
        Rectangle {
            id: headIcon
            width: 32; height: 32
            radius: mc.c.square ? 0 : 8
            color: mc.c.mono ? mc.c.bg : mc.onDeep ? Qt.rgba(1, 1, 1, 0.16) : mc.ai.soft
            border.width: mc.c.mono ? 1 : 0; border.color: mc.c.text
            PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; path: AiPaint.icons.memory; color: mc.onDeep ? "#FFFFFF" : mc.ai.ink }
        }
        Column {
            id: head
            anchors.left: headIcon.right; anchors.leftMargin: 12
            anchors.right: bigNumber.left; anchors.rightMargin: 16
            spacing: 3
            Row {
                spacing: 8
                Text { id: headTitle; text: qsTr("Memory for the AI"); color: mc.ink; font.family: mc.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
                Rectangle {
                    anchors.verticalCenter: headTitle.verticalCenter
                    width: pillText.implicitWidth + 12; height: 18
                    radius: mc.c.square ? 0 : 5
                    color: mc.c.mono ? mc.c.bg : mc.onDeep ? Qt.rgba(1, 1, 1, 0.16) : mc.ai.soft
                    border.width: 1; border.color: mc.c.mono ? mc.c.text : mc.onDeep ? Qt.rgba(1, 1, 1, 0.3) : mc.ai.line
                    Text { id: pillText; anchors.centerIn: parent; text: mc.chosenByPerson ? qsTr("Your choice") : qsTr("Automatic"); color: mc.onDeep ? "#FFFFFF" : mc.ai.ink; font.family: mc.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("How much of this computer’s memory the professor’s AI may use. The rest is for Zirah and your apps. Each model sits where it needs to be.")
                color: mc.muted; font.family: mc.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Column {
            id: bigNumber
            anchors.right: parent.right
            Text {
                anchors.right: parent.right
                text: mc.gbText(mc.shown)
                color: mc.shown > mc.warn + 1e-6 ? (mc.onDeep ? "#FCD34D" : mc.tone.warn.ink) : mc.onDeep ? "#FFFFFF" : mc.ai.ink
                font.family: mc.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.Bold
            }
            Text { anchors.right: parent.right; text: qsTr("of %1").arg(mc.gbText(mc.total)); color: mc.muted; font.family: mc.t.font; font.pixelSize: Theme.fs(11.5) }
        }
    }

    // ---- the slider, with the models on it ----------------------------------------------
    Item {
        id: slider
        width: parent.width
        readonly property real pinRow: Theme.fs(11) + 12
        readonly property int pinRows: pins.reduce((n, p) => Math.max(n, p.row + 1), 1)
        readonly property real trackY: pinRows * pinRow + 14
        readonly property real trackH: 26
        height: trackY + trackH + 8 + 2 * (Theme.fs(11) + 6)
        function xOf(gb) { return Math.max(0, Math.min(width, gb / mc.total * width)) }
        function gbAt(px) { return px / width * mc.total }
        // The models: Zirah's list and the ones here, by what they need; up to
        // four rows so neighbours don't cover each other, and when even that
        // isn't enough a chip moves right of the one before (its line still
        // points to its place)
        readonly property var pins: {
            const list = mc.owner.models.filter((m) => !m.own || m.installed).slice().sort((a, b) => (a.needGB || 0) - (b.needGB || 0))
            const ends = [-1e9, -1e9, -1e9, -1e9]
            const out = []
            for (let i = 0; i < list.length; ++i) {
                const m = list[i]
                const w = pinFont.advanceWidth(m.name) + 26
                const at = xOf(m.needGB || 0)
                let left = Math.max(0, Math.min(width - w, at - 10))
                let row = ends.findIndex((e) => left >= e + 6)
                if (row < 0) {
                    row = ends.indexOf(Math.min.apply(null, ends))
                    left = Math.min(width - w, ends[row] + 6)
                }
                ends[row] = left + w
                out.push({ m: m, at: at, left: left, w: w, row: row })
            }
            return out
        }
        // Lines from each model's chip down to its place, under the chips
        Repeater {
            model: slider.pins
            delegate: Rectangle {
                required property var modelData
                x: modelData.at - 0.5
                y: modelData.row * slider.pinRow + slider.pinRow - 2
                width: 1; height: slider.trackY - y
                color: mc.fitsAt(modelData.m, mc.shown) ? (mc.onDeep ? Qt.rgba(1, 1, 1, 0.45) : mc.ai.line) : (mc.onDeep ? Qt.rgba(1, 1, 1, 0.25) : mc.tone.none.line)
            }
        }
        Repeater {
            model: slider.pins
            delegate: Rectangle {
                id: pin
                required property var modelData
                readonly property bool fits: mc.fitsAt(modelData.m, mc.shown)
                readonly property bool warnIt: modelData.m.inUse === true && !fits
                x: modelData.left
                y: modelData.row * slider.pinRow
                width: modelData.w; height: slider.pinRow - 4
                radius: mc.c.square ? 0 : height / 2
                color: mc.c.mono ? mc.c.bg : warnIt ? mc.tone.warn.soft : fits ? (mc.onDeep ? Qt.rgba(1, 1, 1, 0.16) : mc.tone.ok.soft) : (mc.onDeep ? Qt.rgba(1, 1, 1, 0.06) : mc.tone.none.soft)
                border.width: modelData.m.inUse ? 2 : 1
                border.color: mc.c.mono ? mc.c.text : warnIt ? mc.tone.warn.line : modelData.m.inUse ? (mc.onDeep ? "#FFFFFF" : mc.ai.mid) : fits ? (mc.onDeep ? Qt.rgba(1, 1, 1, 0.35) : mc.tone.ok.line) : (mc.onDeep ? Qt.rgba(1, 1, 1, 0.2) : mc.tone.none.line)
                Accessible.role: Accessible.StaticText
                Accessible.name: (fits ? qsTr("%1 fits") : qsTr("%1 is too big")).arg(modelData.m.name) + ", " + qsTr("needs %1").arg(mc.gbText(modelData.m.needGB || 0))
                Row {
                    anchors.centerIn: parent
                    spacing: 4
                    readonly property color inkHere: mc.c.mono ? mc.c.text : pin.warnIt ? mc.tone.warn.ink : pin.fits ? (mc.onDeep ? "#FFFFFF" : mc.tone.ok.ink) : mc.muted
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 2.6; path: pin.warnIt ? AiPaint.icons.warn : pin.fits ? AiPaint.icons.check : AiPaint.icons.cross; color: parent.inkHere }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: pin.modelData.m.name; color: parent.inkHere; font: pinFont.font }
                }
                HoverHandler { id: pinHover }
                HoverTip {
                    target: pin; hovered: pinHover.hovered
                    text: qsTr("%1 needs about %2").arg(pin.modelData.m.name).arg(mc.gbText(pin.modelData.m.needGB || 0)) + (pin.modelData.m.inUse ? " · " + qsTr("in use") : pin.modelData.m.installed ? "" : " · " + qsTr("not on this computer"))
                }
            }
        }

        // The track: the AI's share from the left, the apps from the right
        Item {
            id: track
            y: slider.trackY
            width: parent.width; height: slider.trackH
            readonly property real awake: mc.inUse ? Math.min(mc.owner.awakeGB(mc.inUse), mc.shown) : 0
            readonly property bool awakeNow: mc.inUse !== null && ((Ai.status.engine || {}).memMB || 0) > 0
            readonly property real appsNow: Math.max(0, mc.owner.usedGB - (awakeNow ? (Ai.status.engine || {}).memMB / 1024 : 0))
            readonly property real r: mc.c.square ? 0 : 6
            Rectangle {
                anchors.fill: parent
                radius: track.r
                color: mc.c.mono ? mc.c.bg : mc.onDeep ? Qt.rgba(1, 1, 1, 0.12) : mc.ai.track
                border.width: mc.c.mono ? 1 : 0; border.color: mc.c.text
            }
            // The apps now, from the right
            Rectangle {
                x: slider.xOf(mc.total - track.appsNow); width: parent.width - x; height: parent.height
                radius: track.r
                color: mc.c.mono ? mc.c.bg : mc.onDeep ? Qt.rgba(1, 1, 1, 0.28) : Paint.alpha(mc.ai.system, 0.55)
                border.width: mc.c.mono ? 1 : 0; border.color: mc.c.text
                clip: true
                Repeater {
                    model: mc.c.mono ? Math.ceil(parent.width / 4) + 6 : 0
                    delegate: Rectangle { required property int index; x: index * 4 - 14; y: -4; width: 1.2; height: 36; rotation: 45; color: mc.c.text }
                }
                Text {
                    anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                    visible: implicitWidth + 16 < parent.width
                    text: qsTr("Apps now · %1").arg(mc.gbText(track.appsNow))
                    color: mc.c.mono ? mc.c.text : mc.onDeep ? "#FFFFFF" : mc.c.text
                    font.family: mc.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    style: mc.c.mono ? Text.Outline : Text.Normal; styleColor: mc.c.bg
                }
            }
            // What Zirah always keeps: hatched, over the apps
            Item {
                x: slider.xOf(mc.most); width: parent.width - x; height: parent.height
                clip: true
                Repeater {
                    model: Math.ceil(parent.width / 6) + 6
                    delegate: Rectangle { required property int index; x: index * 6 - 16; y: -4; width: 1.4; height: 36; rotation: 35; color: mc.onDeep ? Qt.rgba(1, 1, 1, 0.3) : Paint.alpha(mc.c.muted, 0.45) }
                }
            }
            // The AI's share
            Rectangle {
                width: slider.xOf(mc.shown); height: parent.height
                radius: track.r
                color: mc.c.mono ? mc.c.bg : mc.shown > mc.warn + 1e-6 ? Paint.alpha(mc.tone.warn.fill, 0.32) : mc.onDeep ? Qt.rgba(1, 1, 1, 0.3) : Paint.alpha(mc.ai.mid, 0.26)
                border.width: 1
                border.color: mc.c.mono ? mc.c.text : mc.shown > mc.warn + 1e-6 ? mc.tone.warn.line : mc.onDeep ? Qt.rgba(1, 1, 1, 0.55) : mc.ai.line
                // Mono has no tints: fine stripes tell the share from the empty bar
                // (the hatch past it is "Zirah keeps", the black part the model awake)
                Column {
                    visible: mc.c.mono
                    anchors.fill: parent; anchors.margins: 2
                    clip: true
                    spacing: 2
                    Repeater {
                        model: Math.ceil(parent.height / 3)
                        delegate: Rectangle { width: parent.width; height: 1; color: mc.c.text }
                    }
                }
            }
            // The model in use, while it's awake (or what it would take)
            Rectangle {
                visible: track.awake > 0
                width: slider.xOf(track.awake); height: parent.height
                radius: track.r
                color: mc.c.mono ? mc.c.text : mc.onDeep ? "#FFFFFF" : mc.ai.mid
                Text {
                    anchors.left: parent.left; anchors.leftMargin: 9; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 18; elide: Text.ElideRight
                    visible: parent.width > 70
                    text: mc.inUse ? (track.awakeNow ? qsTr("%1 awake · %2") : qsTr("%1 while awake · %2")).arg(mc.inUse.name).arg(mc.gbText(track.awake)) : ""
                    color: mc.c.mono ? mc.c.bg : mc.onDeep ? mc.ai.ink : "#FFFFFF"
                    font.family: mc.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
            }
            // Past ¾: amber, along the bottom
            Rectangle {
                x: slider.xOf(mc.warn); width: Math.max(0, slider.xOf(mc.most) - x)
                y: parent.height - 4; height: 4
                color: mc.c.mono ? mc.c.text : mc.tone.warn.fill
            }
            // The knob
            Rectangle {
                id: knob
                readonly property bool locked: mc.shown > mc.warn + 1e-6
                x: Math.max(-width / 2, Math.min(parent.width - width / 2, slider.xOf(mc.shown) - width / 2))
                y: -4; width: 20; height: parent.height + 8
                radius: mc.c.square ? 0 : 6
                color: mc.c.mono ? mc.c.bg : "#FFFFFF"
                border.width: slide.activeFocus ? 2.5 : 1.5
                border.color: mc.c.mono ? mc.c.text : locked ? mc.tone.warn.fill : mc.ai.mid
                PathIcon {
                    anchors.centerIn: parent; size: 12; lineWidth: 2
                    path: knob.locked ? AiPaint.icons.lock : "M9 7v10 M12 7v10 M15 7v10"
                    color: mc.c.mono ? mc.c.text : knob.locked ? mc.tone.warn.ink : mc.ai.ink
                }
            }
            MouseArea {
                id: slide
                anchors.fill: parent; anchors.topMargin: -6; anchors.bottomMargin: -6
                cursorShape: Qt.SizeHorCursor
                activeFocusOnTab: true
                enabled: Ai.busy === ""
                onPressed: (e) => { forceActiveFocus(); mc.asking = ""; mc.pending = mc.snap(slider.gbAt(e.x)) }
                onPositionChanged: (e) => { if (pressed) mc.pending = mc.snap(slider.gbAt(e.x)) }
                onReleased: mc.settle(mc.shown, false)
                Keys.onLeftPressed: { mc.asking = ""; mc.pending = mc.snap(mc.shown - mc.step); settleLater.restart() }
                Keys.onRightPressed: { mc.asking = ""; mc.pending = mc.snap(mc.shown + mc.step); settleLater.restart() }
                Keys.onDownPressed: { mc.asking = ""; mc.pending = mc.snap(mc.shown - mc.step); settleLater.restart() }
                Keys.onUpPressed: { mc.asking = ""; mc.pending = mc.snap(mc.shown + mc.step); settleLater.restart() }
                Accessible.role: Accessible.Slider
                Accessible.name: qsTr("Memory for the AI")
                Accessible.description: mc.gbText(mc.shown) + ", " + qsTr("of %1").arg(mc.gbText(mc.total))
                Accessible.focusable: true
                Accessible.onIncreaseAction: { mc.pending = mc.snap(mc.shown + mc.step); settleLater.restart() }
                Accessible.onDecreaseAction: { mc.pending = mc.snap(mc.shown - mc.step); settleLater.restart() }
            }
        }

        // The scale, then Automatic, past ¾ and what Zirah keeps
        Repeater {
            model: {
                const every = [1, 2, 5, 10, 20, 50, 100].find((s) => mc.total / s <= 4) || 100
                const out = []
                for (let g = 0; g <= mc.total - every * 0.4; g += every) out.push(g)
                return out
            }
            delegate: Text {
                required property real modelData
                x: Math.max(0, Math.min(slider.width - width, slider.xOf(modelData) - (modelData === 0 ? 0 : width / 2)))
                y: slider.trackY + slider.trackH + 6
                text: modelData === 0 ? "0" : mc.gbText(modelData)
                color: mc.muted; font.family: mc.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        Item {
            id: marks
            y: slider.trackY + slider.trackH + 8 + Theme.fs(11) + 4
            width: parent.width; height: Theme.fs(11) + 4
            readonly property real autoX: slider.xOf(mc.autoGB)
            Row {
                id: autoMark
                x: Math.max(0, Math.min(marks.width - width, marks.autoX - 5))
                spacing: 4
                Text { text: "▲"; color: mc.onDeep ? "#FFFFFF" : mc.ai.ink; font.pixelSize: Theme.fs(9); anchors.verticalCenter: parent.verticalCenter }
                Text { text: qsTr("Automatic"); color: mc.onDeep ? "#FFFFFF" : mc.ai.ink; font.family: mc.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
            }
            Text {
                id: warnMark
                // (moved left of "Zirah keeps" when it would run into it)
                readonly property real want: slider.xOf(mc.warn) + 4
                x: Math.min(want, (keepMark.visible ? keepMark.x : marks.width) - 10 - width)
                visible: mc.warn < mc.most - 0.01 && x > autoMark.x + autoMark.width + 10
                text: qsTr("past ¾: an administrator")
                color: mc.c.mono ? mc.c.text : mc.onDeep ? "#FCD34D" : mc.tone.warn.ink
                font.family: mc.t.font; font.pixelSize: Theme.fs(11)
            }
            Text {
                id: keepMark
                x: marks.width - width
                visible: x > autoMark.x + autoMark.width + 10
                text: qsTr("Zirah keeps %1").arg(mc.gbText(Math.max(0, mc.total - mc.most)))
                color: mc.muted; font.family: mc.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }

    // ---- what it comes to ---------------------------------------------------------------
    Row {
        id: facts
        width: parent.width
        spacing: 12
        readonly property real colW: (width - 2 * spacing) / 3
        readonly property var m: mc.focusModel
        readonly property bool mFits: mc.fitsAt(m, mc.shown)
        readonly property bool past: mc.shown > mc.warn + 1e-6
        // left over once the model is in (none right after "Keep N for it": then only "fits")
        readonly property real spare: !m ? 0 : Math.max(0, mc.shown - (m.inUse ? mc.owner.awakeGB(m) : m.needGB || 0))
        Repeater {
            model: [
                { icon: facts.m ? (facts.mFits ? AiPaint.icons.check : AiPaint.icons.warn) : AiPaint.icons.spark, warn: !!facts.m && !facts.mFits,
                  title: !facts.m ? qsTr("%1 of Zirah’s models fit").arg(mc.owner.listed.filter((x) => mc.fitsAt(x, mc.shown)).length)
                         : facts.mFits ? qsTr("%1 fits").arg(facts.m.name) : qsTr("%1 doesn’t fit").arg(facts.m.name),
                  sub: !facts.m ? qsTr("of the %1 it lists").arg(mc.owner.listed.length)
                       : facts.mFits ? (facts.spare >= 0.05 ? qsTr("with %1 to spare").arg(mc.gbText(facts.spare)) : "")
                       : qsTr("needs %1 more").arg(mc.gbText((facts.m.needGB || 0) - mc.shown)) },
                { icon: AiPaint.icons.memory, warn: mc.total - mc.shown < 3.5,
                  title: qsTr("Your apps keep %1").arg(mc.gbText(Math.max(0, mc.total - mc.shown))),
                  sub: qsTr("%1 in use now").arg(mc.gbText(track.appsNow)) },
                { icon: facts.past ? AiPaint.icons.lock : AiPaint.icons.restart, warn: facts.past,
                  title: qsTr("Applies at once"),
                  sub: facts.past ? qsTr("no restart; an administrator’s password") : qsTr("no restart, no password") }]
            delegate: Item {
                id: fact
                required property var modelData
                width: facts.colW; height: Math.max(32, factWords.implicitHeight)
                Rectangle {
                    id: factIcon
                    width: 28; height: 28
                    radius: mc.c.square ? 0 : 7
                    color: mc.c.mono ? mc.c.bg : fact.modelData.warn ? mc.tone.warn.soft : mc.onDeep ? Qt.rgba(1, 1, 1, 0.16) : mc.ai.soft
                    border.width: mc.c.mono ? 1 : 0; border.color: mc.c.text
                    PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.2; path: fact.modelData.icon; color: mc.c.mono ? mc.c.text : fact.modelData.warn ? mc.tone.warn.ink : mc.onDeep ? "#FFFFFF" : mc.ai.ink }
                }
                Column {
                    id: factWords
                    anchors.left: factIcon.right; anchors.leftMargin: 9; anchors.right: parent.right
                    // one line (nothing to spare): beside the icon's middle
                    anchors.verticalCenter: implicitHeight < factIcon.height ? factIcon.verticalCenter : undefined
                    Text { width: parent.width; wrapMode: Text.Wrap; text: fact.modelData.title; color: mc.ink; font.family: mc.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: fact.modelData.sub; visible: text !== ""; color: mc.muted; font.family: mc.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
        }
    }

    // ---- past ¾: an administrator's password first --------------------------------------
    Rectangle {
        visible: mc.asking === "warn"
        width: parent.width
        height: visible ? warnCol.implicitHeight + 24 : 0
        radius: mc.c.square ? 0 : 8
        color: mc.c.mono ? mc.c.bg : mc.tone.warn.soft
        border.width: 1; border.color: mc.tone.warn.line
        Column {
            id: warnCol
            x: 12; y: 12
            width: parent.width - 24
            spacing: 10
            Row {
                width: parent.width
                spacing: 8
                PathIcon { y: 1; size: 15; lineWidth: 2.2; path: AiPaint.icons.warn; color: mc.tone.warn.ink }
                Text {
                    width: parent.width - 23; wrapMode: Text.Wrap
                    text: qsTr("Your apps would keep only %1. If they need more, the computer slows down, and the AI is stopped first. Giving the AI more than three quarters asks for an administrator’s password.").arg(mc.gbText(Math.max(0, mc.total - mc.target)))
                    color: mc.c.text; font.family: mc.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Row {
                spacing: 8
                AiButton { primary: true; icon: AiPaint.icons.lock; text: qsTr("Give %1…").arg(mc.gbText(mc.target)); enabled: Ai.busy === ""; onClicked: mc.apply(mc.target, false) }
                AiButton {
                    readonly property real back: Math.floor((mc.warn + 1e-6) / mc.step) * mc.step
                    text: qsTr("Give %1 instead").arg(mc.gbText(back))   // (not "Go back to %1": a version elsewhere)
                    onClicked: { if (Math.abs(back - mc.share) < 0.01) mc.cancelAsk(); else mc.apply(back, false) }
                }
            }
        }
    }

    // ---- the model in use wouldn't fit: a smaller one, or keep enough -------------------
    Rectangle {
        id: smallCard
        visible: mc.asking === "small" && mc.inUse !== null
        readonly property var other: visible ? mc.smallerFor(mc.target) : null
        readonly property real keep: mc.inUse ? Math.ceil(((mc.inUse.needGB || 0) - 1e-6) / mc.step) * mc.step : 0
        width: parent.width
        height: visible ? smallCol.implicitHeight + 24 : 0
        radius: mc.c.square ? 0 : 8
        color: mc.c.mono ? mc.c.bg : mc.tone.warn.soft
        border.width: 1; border.color: mc.tone.warn.line
        Column {
            id: smallCol
            x: 12; y: 12
            width: parent.width - 24
            spacing: 10
            Row {
                width: parent.width
                spacing: 8
                PathIcon { y: 1; size: 15; lineWidth: 2.2; path: AiPaint.icons.warn; color: mc.tone.warn.ink }
                Text {
                    width: parent.width - 23; wrapMode: Text.Wrap
                    text: !mc.inUse ? ""
                          : (qsTr("%1 needs about %2.").arg(mc.inUse.name).arg(mc.gbText(mc.inUse.needGB || 0)) + " "
                             + (smallCard.other ? qsTr("With %1 the professor would answer with %2, the biggest model here that fits.").arg(mc.gbText(mc.target)).arg(smallCard.other.name)
                                                : qsTr("No model on this computer fits in %1: get a smaller one first.").arg(mc.gbText(mc.target)))
                             + " " + qsTr("Nothing changes until you pick."))
                    color: mc.c.text; font.family: mc.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Row {
                spacing: 8
                AiButton {
                    visible: smallCard.other !== null
                    primary: true
                    text: smallCard.other ? (mc.targetAuto ? qsTr("Use %1 on Automatic").arg(smallCard.other.name) : qsTr("Use %1 with %2").arg(smallCard.other.name).arg(mc.gbText(mc.target))) : ""
                    enabled: Ai.busy === ""
                    onClicked: { Ai.use(smallCard.other.id); mc.apply(mc.target, mc.targetAuto) }
                }
                AiButton {
                    visible: smallCard.other === null
                    primary: true
                    text: qsTr("Get a smaller model")
                    onClicked: { mc.cancelAsk(); mc.owner.startPicking() }
                }
                AiButton {
                    text: mc.inUse ? qsTr("Keep %1 for %2").arg(mc.gbText(Math.max(smallCard.keep, mc.least))).arg(mc.inUse.name) : ""
                    onClicked: {
                        const keep = Math.max(smallCard.keep, mc.least)
                        if (Math.abs(keep - mc.share) < 0.01) mc.cancelAsk()
                        else mc.settle(keep, false)
                    }
                }
            }
        }
    }

    // ---- Automatic, and a new amount waiting for an answer ------------------------------
    Row {
        width: parent.width
        spacing: 8
        PathIcon { y: 1; size: 13; lineWidth: 2.2; path: AiPaint.icons.info; color: mc.muted }
        Text {
            id: autoWords
            width: Math.min(implicitWidth, parent.width - 21 - (backLink.visible ? backLink.implicitWidth + 12 : 0))
            wrapMode: Text.Wrap
            text: ((mem.waiting === true) ? qsTr("The new amount applies once the answer it’s writing is done.") + " " : "")
                  + (mc.chosenByPerson ? qsTr("Automatic would give %1: half the memory and 1 GB.").arg(mc.gbText(mc.autoGB))
                                       : qsTr("Automatic gives %1: half the memory and 1 GB. Move the slider to give it more or less.").arg(mc.gbText(mc.autoGB)))
            color: mc.muted; font.family: mc.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            id: backLink
            visible: mc.chosenByPerson && mc.asking === ""
            text: qsTr("Back to automatic")
            color: mc.c.mono || mc.onDeep ? mc.ink : mc.c.accent
            font.family: mc.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            font.underline: mc.c.mono || backMouse.containsMouse
            Accessible.role: Accessible.Link
            Accessible.name: text
            Accessible.onPressAction: mc.settle(mc.autoGB, true)
            MouseArea { id: backMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; enabled: Ai.busy === ""; onClicked: mc.settle(mc.autoGB, true) }
        }
    }
}
