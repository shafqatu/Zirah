import QtQuick
import QtQuick.Window
import Ferrix.Ui
import Ferrix.Shell

// What one throwaway locker has done so far (once.h; the boards OnceOpen
// "While it runs" and OnceKinds "A link"): what it sees, the sites it tried,
// what it wrote and started, and "Close it and throw it away". Opened by the
// "Just this once" chip on its window, right under it, on whichever screen
// that is (one of these per screen, Main.qml), or from the top bar's list.
//
// One that's set to ask, and tried a site, opens it by itself, the internet
// first. Then it never takes the keyboard, so typing in a window can't answer
// by accident, and its buttons rest for a moment, so a click on its way to
// something else can't either.
//
// The names in it were chosen by what was opened: plain text, all of them.
Window {
    id: win
    required property var target          // the screen this one is for
    // Its place is where the chip is on the screen: Layer doesn't swap it in a
    // language read from the right
    property bool keepSides: true
    screen: target
    x: target ? target.virtualX : 0
    y: target ? target.virtualY : 0
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: t.dark === true
    readonly property real ir: c.square ? 0 : 8

    readonly property bool open: target !== null && Once.panel !== "" && Once.panelScreen === target.name
    readonly property bool asking: open && Once.asking
    // Its state, kept while the panel goes off the screen
    readonly property var live: open ? Once.lockers[Once.panel] || null : null
    property var l: ({})
    onLiveChanged: if (live) l = live
    readonly property string shownId: l.id || ""
    readonly property bool link: l.kind === "link"
    readonly property bool starting: l.state === "starting"
    readonly property bool going: l.state === "closing" || l.busy === "throw"
    // Where the internet's row stands: decided as the panel opens, so nothing moves under the pointer
    property bool netFirst: false
    property double shownAt: 0

    readonly property int contentW: (link ? 358 : 380) + 2
    readonly property int contentH: Math.ceil(col.implicitHeight) + 32 + 2
    // (the classic looks' hard shadow, beside the card as below it)
    readonly property int spare: t.hardShadow ? 4 : 0
    width: contentW + spare
    height: 8

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorLeft, -1, Layer.KeyboardNone, "ferrix-panel")
        presence.ready = true
    }
    Presence { id: presence; window: win; shown: win.open; onBeforeShow: win.settle() }

    // The panel's place and the surface's size. The surface has room to spare
    // below the card, for a list of sites that grows: a shown surface is never
    // resized (Popup.qml), so past that it's taken down and put up again.
    property int left: 0
    property int top: 0
    function place() {
        const at = Once.panelAt, sw = target.width, sh = target.height
        // The same side as the thing it hangs from: its right end, or the pill's
        // outer end when the bar is turned round
        const x = at.width <= 0 ? sw - 200 - contentW : Once.underPill && Say.rightToLeft ? at.x : at.x + at.width - contentW
        left = Math.round(Math.max(6, Math.min(x, sw - contentW - 6)))
        const under = Once.underPill ? Shell.barHeight + 4 : at.y + at.height + 6
        top = Math.round(Math.max(6, Math.min(under, sh - contentH - 8)))
    }
    function settle() {
        netFirst = l.asks === true
        Shell.polishNow(win)              // (the order of the rows may have changed)
        place()
        width = contentW + spare
        height = Math.min(contentH + 160, Math.max(contentH, target.height - top - 8))
        Layer.setMargins(win, top, 0, 0, left - (Say.rightToLeft ? spare : 0))
        Layer.setLayer(win, Guide.busy ? Layer.Top : Layer.Overlay)     // (his card stays in front, Popup.qml)
        updateInput()
        shownFor = wanted
        shownAt = Date.now()
        Qt.callLater(() => body.forceActiveFocus())
        repaint.kick()
    }
    // Another one's, or the chip clicked while it asked by itself: it goes there
    property string shownFor: ""
    readonly property string wanted: open ? Once.panel + (Once.asking ? " asks" : Once.underPill ? " pill" : " chip") : ""
    onWantedChanged: if (wanted !== "" && shownFor !== "" && wanted !== shownFor) again()
    function again() {
        if (!open || !visible) return
        shownAt = Date.now()
        visible = false
        up.restart()
    }
    // (a surface taken down and put up in one go keeps its old size)
    Timer { id: up; interval: 30; onTriggered: if (win.open) { win.settle(); win.visible = true } }
    onContentHChanged: if (open && visible) { if (contentH > height) again(); else updateInput() }
    onOpenChanged: { updateInput(); if (!open) { up.stop(); shownFor = "" } }

    function updateInput() {
        if (open) Layer.setInputRect(win, 0, 0, contentW, contentH)
        else Layer.setInputRect(win, 0, 0, 1, 1)
        Layer.setKeyboard(win, open && !asking ? Layer.KeyboardOnDemand : Layer.KeyboardNone)
    }
    onActiveChanged: if (!active && open && visible && !asking && Date.now() - shownAt > 400) Shell.closePanels()
    function press(what) { if (Date.now() - shownAt > (asking ? 700 : 0)) what() }

    // ---- The words
    // A site's name in a sentence: in one piece over the lines, so it can't be taken for
    // another, and with its own direction in a language read from the right
    function part(site) {
        const s = String(site).replace(/-/g, "-\u2060")
        return Say.rightToLeft ? "\u2068" + s + "\u2069" : s
    }
    function sitesText(sites) {
        const shown = sites.slice(0, 3).map(part).join(Guide.listComma())
        return sites.length > 3 ? qsTr("%1 and %n more", "", sites.length - 3).arg(shown) : shown
    }
    function netText() {
        const sites = l.sites || [], n = sites.length
        if (l.online) return n === 0 ? qsTr("On for this once, through the app firewall.")
                           : n === 1 ? qsTr("On for this once, through the app firewall. 1 site: %1").arg(sitesText(sites))
                                     : qsTr("On for this once, through the app firewall. %n sites: %1", "", n).arg(sitesText(sites))
        return n === 0 ? qsTr("Off. It hasn’t tried to go online.")
             : n === 1 ? qsTr("Off. It tried 1 site: %1").arg(sitesText(sites)) : qsTr("Off. It tried %n sites: %1", "", n).arg(sitesText(sites))
    }
    function wordsOf(key) {
        if (key === "files") return qsTr("It sees only %1, a copy").arg(l.file || l.name || "")
        if (key === "net") return netText()
        if (key === "written") {
            const n = l.files || 0, size = Once.sizeText(l.bytes || 0)
            return n === 0 ? qsTr("Nothing yet") : n === 1 ? qsTr("1 file, %1, in its own space").arg(size) : qsTr("%n files, %1, all in its own space", "", n).arg(size)
        }
        const p = (l.programs || []).length
        return p === 0 ? qsTr("Nothing yet") : p === 1 ? qsTr("1 program, inside") : qsTr("%n programs, all inside", "", p)
    }
    readonly property var parts: ({
        files: { label: qsTr("Your files"), d: "M3 6.5a1.5 1.5 0 0 1 1.5-1.5H9l2 2.5h8.5A1.5 1.5 0 0 1 21 9v9.5a1.5 1.5 0 0 1-1.5 1.5h-15A1.5 1.5 0 0 1 3 18.5z" },
        net: { label: qsTr("The internet"), d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z" },
        written: { label: qsTr("Written"), d: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6" },
        started: { label: qsTr("Started"), d: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z" }
    })
    function passwordText() {
        const p = l.page || {}
        if (!p.known) return qsTr("This page asks for a password. Ferrix Passwords doesn’t fill in here: check the address is the one you expect.")
        return p.saved ? qsTr("This page asks for a password. Ferrix Passwords has one for %1, but it doesn’t fill in here.").arg(part(p.host || l.name))
                       : qsTr("This page asks for a password. Ferrix Passwords has none for %1: you’ve never signed in there.").arg(part(p.host || l.name))
    }

    // ---- The colours of a row's box, as the boards have them
    readonly property color okInk: mono ? t.text : dark ? "#4ADE80" : t.style === "unix" ? "#2F7D32" : t.style === "gray" ? "#1E7B1E" : "#15803D"
    readonly property color okSoft: dark ? Qt.rgba(0.29, 0.87, 0.5, 0.14) : Qt.rgba(0.086, 0.64, 0.29, 0.12)
    readonly property color warnInk: mono ? t.text : dark ? "#FBBF24" : "#B45309"
    readonly property color warnSoft: dark ? Qt.rgba(0.984, 0.749, 0.141, 0.14) : Qt.rgba(0.96, 0.62, 0.043, 0.14)
    readonly property color warnLine: mono ? t.text : dark ? Qt.rgba(0.984, 0.749, 0.141, 0.45) : Qt.rgba(0.85, 0.467, 0.024, 0.45)
    readonly property color plainSoft: dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0.06, 0.09, 0.165, 0.06)

    // (the dark glossy looks are lighter at the top: words straight on the panel need more)
    readonly property color quiet: t.gloss && dark ? Qt.tint(t.muted, Qt.alpha(t.text, 0.65)) : t.muted

    component Words: Text {
        width: parent ? parent.width : 0
        wrapMode: Text.Wrap; textFormat: Text.PlainText
        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
        lineHeight: 1.18
    }

    Item {
        anchors.fill: parent
        opacity: win.open && win.width > 1 && win.height > 1 ? 1 : 0          // see Popup.qml
        Glass { kind: "pop"; width: win.contentW; height: win.contentH }
        Repainter { id: repaint }
        Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
        FocusScope {
            id: body
            x: 1; y: 1
            width: win.contentW - 2; height: win.contentH - 2
            focus: true
            Keys.onEscapePressed: Shell.closePanels()
            Accessible.role: win.asking ? Accessible.AlertMessage : Accessible.Dialog
            Accessible.name: title.text + ". " + (win.l.title || "") + (win.netFirst ? ". " + win.netText() : "")

            Column {
                id: col
                x: 16; y: 16
                width: parent.width - 32
                spacing: 10

                Row {
                    spacing: 8
                    PathIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 16; lineWidth: 2.2; color: win.t.text
                        path: "M7 3h10 M7 21h10 M8 3c0 4.5 8 4.5 8 9s-8 4.5-8 9 M16 3c0 4.5-8 4.5-8 9s8 4.5 8 9"
                    }
                    Text {
                        id: title
                        readonly property string age: Once.ageText(win.l.started || 0, Once.now)
                        text: age === "" ? qsTr("Just this once") : qsTr("Just this once · %1").arg(age)
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                    }
                }
                Words {
                    color: win.quiet
                    text: win.starting && !win.link ? qsTr("%1 runs in a locker of its own, and everything in it goes when it closes.").arg(win.l.title || "")
                        : !win.link ? qsTr("%1 runs in a locker of its own. Everything below goes when it closes.").arg(win.l.title || "")
                        : win.l.from ? qsTr("A fresh %1, opened from %2. It has none of your cookies, history or saved passwords, and Ferrix Passwords doesn’t fill in here.").arg(win.l.app || "Firefox").arg(win.l.from)
                                     : qsTr("A fresh %1. It has none of your cookies, history or saved passwords, and Ferrix Passwords doesn’t fill in here.").arg(win.l.app || "Firefox")
                }

                // On its way: the step it's at
                Column {
                    visible: win.starting
                    width: parent.width
                    spacing: 7
                    Words { text: win.l.step || qsTr("Getting its locker ready…"); color: win.t.text }
                    Rectangle {
                        id: track
                        width: parent.width; height: 6; radius: win.c.square ? 0 : 3
                        color: win.mono ? "transparent" : win.plainSoft
                        border.width: win.mono ? 1 : 0; border.color: win.t.text
                        clip: true
                        Accessible.role: Accessible.ProgressBar
                        Accessible.name: win.l.step || ""
                        Rectangle {
                            id: bar
                            readonly property bool known: (win.l.progress ?? -1) >= 0
                            height: parent.height; radius: parent.radius
                            width: known ? Math.round(parent.width * win.l.progress) : Math.round(parent.width * 0.3)
                            color: win.mono ? win.t.text : win.t.accent
                            // How far isn't known: it goes along, or stands still with less motion
                            NumberAnimation on x {
                                running: win.visible && win.starting && !bar.known && !Theme.reduceMotion
                                from: -bar.width; to: track.width; duration: Theme.durRun; loops: Animation.Infinite
                                onRunningChanged: if (!running) bar.x = 0
                            }
                        }
                    }
                }

                // A link's page asks for a password
                Rectangle {
                    visible: win.link && (win.l.page || {}).password === true
                    width: parent.width
                    height: Math.max(16, warnText.implicitHeight) + 20
                    radius: win.ir
                    color: win.mono ? win.t.popSolid : win.warnSoft
                    border.width: 1; border.color: win.warnLine
                    PathIcon { x: 13; y: 12; size: 16; lineWidth: 2.2; path: "M12 4l9 16H3z M12 10v4 M12 17h.01"; color: win.warnInk }
                    Words { id: warnText; x: 39; y: 10; width: parent.width - 52; text: win.passwordText(); color: win.t.text }
                }

                Repeater {
                    model: win.link || win.starting ? [] : win.netFirst ? ["net", "files", "written", "started"] : ["files", "net", "written", "started"]
                    Rectangle {
                        id: fact
                        required property string modelData
                        readonly property bool net: modelData === "net"
                        readonly property bool ok: modelData === "files" || (net && win.l.online === true)
                        readonly property bool warn: net && !ok && (win.l.sites || []).length > 0
                        width: col.width
                        height: Math.max(26, facts.implicitHeight) + 20
                        radius: win.ir
                        color: win.t.cardBg
                        border.width: 1; border.color: win.t.cardBorder
                        Rectangle {
                            x: 11; y: 10
                            width: 26; height: 26; radius: win.c.square ? 0 : 4
                            color: win.mono ? win.t.popSolid : fact.ok ? win.okSoft : fact.warn ? win.warnSoft : win.plainSoft
                            border.width: win.mono ? 1 : 0; border.color: win.t.text
                            PathIcon {
                                anchors.centerIn: parent; size: 14; lineWidth: 2.1
                                path: win.parts[fact.modelData].d
                                color: fact.ok ? win.okInk : fact.warn ? win.warnInk : win.mono ? win.t.text : win.t.muted
                            }
                        }
                        Column {
                            id: facts
                            x: 47; y: 10
                            width: parent.width - 58
                            spacing: 2
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: win.parts[fact.modelData].label
                                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold
                            }
                            Words { font.pixelSize: Theme.fs(12); lineHeight: 1.12; text: win.wordsOf(fact.modelData) }
                            Flow {
                                visible: fact.net && win.l.online !== true
                                width: parent.width
                                topPadding: 5
                                spacing: 8
                                PushButton {
                                    height: 26; padding: 10; fontSize: 12
                                    enabled: !win.going && win.l.busy !== "online"
                                    text: qsTr("Let it go online")
                                    onClicked: win.press(() => Once.letOnline(win.shownId))
                                }
                                PushButton {
                                    visible: win.l.asks === true
                                    height: 26; padding: 10; fontSize: 12
                                    text: qsTr("Keep it off")
                                    onClicked: win.press(() => Shell.closePanels())
                                }
                            }
                        }
                    }
                }

                Words {
                    visible: win.link && !win.starting
                    color: win.quiet
                    font.pixelSize: Theme.fs(12)
                    text: qsTr("Online for this once, through the app firewall. What it downloads stays inside unless you keep it when it closes.")
                }
                PushButton {
                    width: parent.width; height: 32
                    primary: true
                    enabled: !win.going
                    text: win.going ? qsTr("Closing it…") : qsTr("Close it and throw it away")
                    onClicked: win.press(() => Once.throwAway(win.shownId))
                }
            }
        }
    }
}
