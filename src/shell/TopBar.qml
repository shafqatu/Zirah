import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.Shell

// The top bar: launcher, overview and the focused app on the left; the
// status items on the right, in the style chosen in Control Panel ›
// Appearance › Top bar (StatusArea.qml, barmodel.js).
//
// The bar is 30, 34 or 40 pixels high (Compact, Standard, Large). The window
// is always 40 high and only its top part is drawn, takes input and keeps
// windows away: resizing a shown layer surface leaves stale pixels with the
// software renderer, so the size never changes after the first frame.
Window {
    id: win
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint
    height: 40
    width: Screen.width
    readonly property var t: Theme.t
    readonly property int barH: Shell.barHeight
    Component.onCompleted: {
        Layer.setup(win, Layer.Top, Layer.AnchorTop | Layer.AnchorLeft | Layer.AnchorRight,
                    barH, Layer.KeyboardNone, "ferrix-bar")
        updateInput()
        visible = true
    }
    onBarHChanged: { Layer.setExclusiveZone(win, barH); updateInput(); repaint.kick() }
    onWidthChanged: updateInput()
    function updateInput() { Layer.setInputRect(win, 0, 0, width, barH) }

    // Where one of the bar's things is on the screen, for the professor's ring
    // (GuideHost.qml): start, over, app, quick (the network, sound and battery
    // signs), clock, power, face. Null when it isn't there.
    function guideRect(what) {
        if (what === "signs") what = "quick"
        const item = what === "start" ? launcherButton : what === "over" ? overviewButton : what === "app" ? appButton : what === "face" ? professor : null
        if (item) {
            if (!item.visible) return null
            const p = item.mapToItem(bar, 0, 0)
            return Qt.rect(Math.round(p.x), Math.round(p.y), Math.round(item.width), Math.round(item.height))
        }
        const r = status.cellRect(what)
        if (!r) return null
        const p = status.mapToItem(bar, r.x, r.y)
        return Qt.rect(Math.round(p.x), Math.round(p.y), Math.round(r.width), Math.round(r.height))
    }

    // What a click on a status item opens
    function act(action) {
        if (action === "activity") Shell.openTaskManager()
        else if (action === "network") Security.openNetworkMonitor()
        else if (action === "power") Shell.togglePanel("power")
        else if (action === "sharing") Shell.openSettingsPage("sharing")
        else if (action === "screenshared") Shell.togglePanel("screenshared")
        else if (action === "updates") Shell.openSettingsPage("updates")
        else if (action !== "") Shell.togglePanel(action)
    }

    // The fullest level of the status area that fits next to the left side.
    // The left side is measured with the app's name even when level 3 hides
    // it, so the choice doesn't feed back on itself.
    TextMetrics { id: appName; text: Shell.focused.name || ""; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
    readonly property real leftWidth: 6 + 34 + 2 + 32 + (Shell.focused.name !== undefined ? 2 + appName.width + 34 : 0)
    // (less the recording or sharing light, which always shows in full)
    readonly property real room: width - leftWidth - 24 - (captureLight.width > 0 ? captureLight.width + 5 : 0)
                                 - (castLight.width > 0 ? castLight.width + 5 : 0)
                                 - (keysLight.width > 0 ? keysLight.width + 5 : 0)
                                 - (phoneLight.width > 0 ? phoneLight.width + 5 : 0)
                                 - (readerLight.width > 0 ? readerLight.width + 6 : 0)
                                 - (typingLight.width > 0 ? typingLight.width + 6 : 0)
                                 - (nextEventLight.width > 0 ? nextEventLight.width + 6 : 0)
                                 - (cloudsLight.width > 0 ? cloudsLight.width + 6 : 0)
                                 - (timerLight.width > 0 ? timerLight.width + 6 : 0)
                                 - (onceLight.fullWidth > 0 ? onceLight.fullWidth + 6 : 0)
                                 - (travelLight.fullWidth > 0 ? travelLight.fullWidth + 6 : 0)
                                 - (professor.width > 0 ? professor.width + 5 : 0)
    readonly property int level: m0.implicitWidth <= room ? 0 : m1.implicitWidth <= room ? 1 : m2.implicitWidth <= room ? 2 : 3

    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
    Item {
    anchors.fill: parent
    opacity: win.width > 1 && win.height > 1 ? 1 : 0   // see Popup.qml

    // Hidden copies, one per level, only to measure (they draw nothing)
    Item {
        y: -100; opacity: 0; enabled: false
        StatusArea { id: m0; level: 0; measureOnly: true }
        StatusArea { id: m1; level: 1; measureOnly: true }
        StatusArea { id: m2; level: 2; measureOnly: true }
        StatusArea { id: m3; level: 3; measureOnly: true }
    }

    Item {
        id: bar
        width: parent.width
        height: win.barH
        Glass { kind: "bar"; anchors.fill: parent; shadow: false }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.t.barBorder }

        // Left: launcher, overview, app menu.
        Row {
            id: leftRow
            anchors { left: parent.left; leftMargin: 6; verticalCenter: parent.verticalCenter }
            spacing: 2
            BarButton {
                id: launcherButton
                tip: "Launcher (Super)"
                active: Shell.openPanel === "launcher" || drop.containsDrag
                quiet: true
                width: 34
                onClicked: Shell.toggleLauncher()
                // The door tile (LauncherMark.qml): 18 px, 22 on the Large bar
                LauncherMark {
                    size: win.barH >= 40 ? 22 : 18
                    hovered: launcherButton.hovered
                    held: launcherButton.active
                    open: Shell.openPanel === "launcher"
                    dropping: drop.containsDrag
                }
            }
            BarButton {
                id: overviewButton
                tip: "Overview (Super+Tab)"
                width: 32
                onClicked: Shell.toggleOverview()
                Shape {   // (straight lines only: crisper without smoothing at sizes like 125%)
                    width: 16; height: 16
                    ShapePath {
                        strokeColor: win.t.barText; strokeWidth: 2; fillColor: "transparent"; joinStyle: ShapePath.RoundJoin
                        PathMove { x: 2; y: 3 } PathLine { x: 9.5; y: 3 } PathLine { x: 9.5; y: 8.5 } PathLine { x: 2; y: 8.5 } PathLine { x: 2; y: 3 }
                        PathMove { x: 6.5; y: 7.5 } PathLine { x: 14; y: 7.5 } PathLine { x: 14; y: 13 } PathLine { x: 6.5; y: 13 } PathLine { x: 6.5; y: 7.5 }
                    }
                }
            }
            BarButton {
                id: appButton
                visible: Shell.focused.name !== undefined
                active: Shell.openPanel === "appmenu"
                onClicked: Shell.togglePanel("appmenu")
                Text { visible: win.level < 3; text: Shell.focused.name || ""; color: win.t.barText; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Shape {
                    preferredRendererType: Shape.CurveRenderer
                    width: 10; height: 10; anchors.verticalCenter: parent.verticalCenter
                    ShapePath { strokeColor: win.t.barText; strokeWidth: 2.2; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        PathMove { x: 2; y: 3.5 } PathLine { x: 5; y: 6.5 } PathLine { x: 8; y: 3.5 } }
                }
            }
        }

        // A software package dropped on the launcher button is installed (the installer asks first)
        DropArea {
            id: drop
            x: leftRow.x + launcherButton.x; y: leftRow.y + launcherButton.y
            width: launcherButton.width; height: launcherButton.height
            keys: ["text/uri-list"]
            onDropped: (ev) => {
                if (!ev.hasUrls || ev.urls.length === 0) return
                const url = ev.urls[0].toString()
                if (!url.startsWith("file://")) return
                // A picture: others like it (search by meaning, when it's on)
                if (Search.byMeaning && /\.(jpe?g|png|webp|heic|heif|avif)$/i.test(url)) { Shell.findSimilar(decodeURIComponent(url.substring(7))); ev.accept(Qt.CopyAction); return }
                Shell.installPackage(decodeURIComponent(url.substring(7)))
                ev.accept()
            }
        }

        // The top-right corner is the power button too, so a pointer thrown
        // into the corner lands on it (the button itself sits a little way
        // in). Under the status items, which keep their own clicks.
        MouseArea {
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            width: 38
            cursorShape: Qt.PointingHandCursor
            Accessible.ignored: true
            onClicked: win.act("power")
        }

        // Right: the status items
        StatusArea {
            id: status
            anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
            level: win.level
            onAct: (action) => win.act(action)
        }
        // An update waits for a restart: a dot on the power button, the last
        // item (where StatusRow puts a cell's badge; updates.cpp)
        Rectangle {
            visible: SystemUpdates.ready
            anchors { right: status.right; rightMargin: -1; top: status.top; topMargin: 1 }
            width: 8; height: 8
            radius: win.t.style === "unix" || win.t.style === "gray" || win.t.style === "mono" ? 2 : 4
            color: win.t.style === "mono" ? "#000000" : "#F59E0B"
            border.width: 1
            border.color: win.t.style === "mono" ? "#FFFFFF" : win.t.barSolid
        }
        // The helper's face: his card (ProfessorPanel.qml). He sits still up
        // here, so he costs nothing (Control Panel › Notifications hides him)
        BarButton {
            id: professor
            readonly property bool shown: Shell.prefs["professor.show"] !== false
            visible: shown
            anchors { right: status.left; rightMargin: shown ? 5 : 0; verticalCenter: parent.verticalCenter }
            width: shown ? 34 : 0
            height: Math.min(31, win.barH - 2)
            active: Shell.openPanel === "professor"
            tip: professor.working ? qsTr("Professor: thinking") : professor.aiState === "paused" ? qsTr("Professor: the AI is paused")
                 : Weekly.waiting !== "" ? qsTr("Professor: last week’s report is ready") : qsTr("Professor: ask, or tell him what to do")
            Accessible.role: Accessible.Button
            Accessible.name: tip
            // (the tour ends with a click on him)
            onClicked: if (Guide.wantsFace) Guide.faceClicked(); else win.act("professor")
            readonly property string aiState: Ai.present && Ai.on ? (Ai.status.state || "") : ""
            readonly property bool working: aiState === "working" || aiState === "starting"
            // (one item: the button lays its children out in a row)
            Item {
                width: face.box; height: face.box
                Image {
                    id: face
                    readonly property int box: Math.min(29, win.barH - 3)
                    anchors.fill: parent
                    source: professor.shown ? "file:///usr/share/ferrix/professor/face-" + (win.t.style === "mono" ? "pen" : "ink") + ".webp" : ""
                    sourceSize: Qt.size(box * Screen.devicePixelRatio, box * Screen.devicePixelRatio)
                    smooth: true; mipmap: true
                }
                // The one door to the professor and the AI (16 Dec 2026): a ring
                // turns while he works, a thin one shows the AI is awake, a small
                // mark that it's paused; nothing while it's asleep or off. Only a
                // turning ring costs repaints.
                Shape {
                    id: ring
                    visible: professor.working || professor.aiState === "ready"
                    anchors.centerIn: face
                    width: face.box + 4; height: width
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: win.t.style === "mono" ? win.t.barText : Theme.c.accent
                        strokeWidth: professor.working ? 2.2 : 1.2
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        PathAngleArc {
                            centerX: ring.width / 2; centerY: ring.height / 2
                            radiusX: ring.width / 2 - 1.2; radiusY: radiusX
                            startAngle: -90
                            sweepAngle: professor.working ? 250 : 360
                        }
                    }
                    RotationAnimator on rotation {
                        running: professor.working && ring.visible && !Theme.reduceMotion
                        from: 0; to: 360; duration: Theme.durBreath
                        loops: Animation.Infinite
                    }
                    opacity: professor.working ? 1 : 0.55
                }
                Rectangle {
                    visible: professor.aiState === "paused" || professor.aiState === "broken"
                    anchors { right: face.right; bottom: face.bottom; rightMargin: -2; bottomMargin: -1 }
                    width: 10; height: 10; radius: win.t.style === "mono" || win.t.style === "unix" || win.t.style === "gray" ? 2 : 5
                    color: professor.aiState === "broken" ? "#D97706" : (win.t.style === "mono" ? win.t.barText : "#64748B")
                    border.width: 1; border.color: win.t.style === "mono" ? "#FFFFFF" : win.t.barSolid
                    Row {
                        visible: professor.aiState === "paused"
                        anchors.centerIn: parent; spacing: 1.5
                        Rectangle { width: 1.5; height: 5; color: "#FFFFFF" }
                        Rectangle { width: 1.5; height: 5; color: "#FFFFFF" }
                    }
                }
                // His weekly report waits to be read (src/report)
                Rectangle {
                    visible: Weekly.waiting !== ""
                    anchors { right: face.right; top: face.top; rightMargin: -3; topMargin: -1 }
                    width: 10; height: 10; radius: win.t.style === "mono" || win.t.style === "unix" || win.t.style === "gray" ? 2 : 5
                    color: win.t.style === "mono" ? "#000000" : "#F59E0B"
                    border.width: 1; border.color: win.t.style === "mono" ? "#FFFFFF" : win.t.barSolid
                }
            }
        }
        // What's open just this once, in throwaway lockers (OnceLight.qml, once.h)
        OnceLight {
            id: onceLight
            anchors { right: professor.left; rightMargin: width > 0 ? 6 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
            compact: win.level >= 2
            onAct: (action) => win.act(action)
        }
        // (its list and panel reach a little past its end, as drawn)
        Binding { target: Once; property: "pill"; value: onceLight.width > 0 ? Qt.rect(onceLight.x, 0, onceLight.width + 136, win.barH) : Qt.rect(0, 0, 0, 0) }
        // The suitcase while something waits at home (src/travel: TravelLight.qml, its card TravelPanel.qml)
        TravelLight {
            id: travelLight
            anchors { right: onceLight.left; rightMargin: width > 0 ? 6 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
            compact: win.level >= 2
            onAct: (action) => win.act(action)
        }
        Binding { target: TravelGuard; property: "pill"; value: travelLight.width > 0 ? Qt.rect(travelLight.x, 0, travelLight.width, win.barH) : Qt.rect(0, 0, 0, 0) }
        // The red light while something records or shares the screen, just
        // left of them (beside remote desktop's "Screen shared")
        // Sticky keys: the modifiers held for the next key, or locked on
        // (KeysLight.qml, Accessibility › Typing help)
        // A linked phone: the teal item with its battery and new texts (PhoneLight.qml, phone.h)
        PhoneLight {
            id: phoneLight
            anchors { right: travelLight.left; rightMargin: width > 0 ? 5 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
            compact: win.level >= 2
            onAct: (action) => win.act(action)
        }
        KeysLight {
            id: keysLight
            anchors { right: phoneLight.left; rightMargin: width > 0 ? 5 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
            pal: status.pal
        }
        // Live captions listening show as the recording light's "Sound · Live
        // captions" (it records the computer's sound): no light of their own
        CaptureLight {
            id: captureLight
            anchors { right: keysLight.left; rightMargin: width > 0 ? 5 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
            pal: status.pal
            onAct: (action) => win.act(action)
        }
        // The rose light while something is cast to a TV (CastLight.qml)
        CastLight {
            id: castLight
            anchors { right: captureLight.left; rightMargin: width > 0 ? 5 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
            onAct: (action) => win.act(action)
        }
        // Now playing, from whichever app plays (MediaLight.qml, media.cpp)
        MediaLight {
            id: mediaLight
            anchors { right: castLight.left; rightMargin: width > 0 ? 6 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
            compact: win.level >= 2
            onAct: (action) => win.act(action)
        }
        // The violet light while the screen reader runs (ReaderLight.qml, reader.h)
        ReaderLight {
            id: readerLight
            anchors { right: mediaLight.left; rightMargin: width > 0 ? 6 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
        }
        // The way to type in use ("EN", "拼"), the typing menu (TypingLight.qml, typing.h)
        TypingLight {
            id: typingLight
            anchors { right: readerLight.left; rightMargin: width > 0 ? 6 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
        }
        // The next event, from 15 minutes before and while it lasts (NextEventLight.qml, agenda.h)
        NextEventLight {
            id: nextEventLight
            anchors { right: typingLight.left; rightMargin: width > 0 ? 6 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
            onAct: (action) => win.act(action)
        }
        // Cloud drives: only while files go up or something needs you (CloudsLight.qml, src/clouds)
        CloudsLight {
            id: cloudsLight
            anchors { right: nextEventLight.left; rightMargin: width > 0 ? 6 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
            onAct: (action) => win.act(action)
        }
        // A timer counting down, or the stopwatch (TimerLight.qml, Ferrix Clocks)
        TimerLight {
            id: timerLight
            anchors { right: cloudsLight.left; rightMargin: width > 0 ? 6 : 0; verticalCenter: parent.verticalCenter }
            sz: status.sz
            onAct: (action) => win.act(action)
        }
    }
    }
}
