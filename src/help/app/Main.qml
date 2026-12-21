import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Help
import "help/Pages.js" as Pages
import "CpItems.js" as CpItems

// Zirah Help: one panel floating on the theme's backdrop, like Zirah's other
// apps. The first page (HomeView), a list of questions (QuestionList: a topic,
// or what there is about an app or a Control Panel page) and a question's own
// page (PageView). Back goes the way the person came.
Window {
    id: win
    width: 1000; height: 660
    minimumWidth: 560; minimumHeight: 440
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Zirah Help")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool him: Appearance.prefs["professor.show"] !== false

    // ---- where the person is ----
    // { view: home | topic | about | page, id, name, search }: the last one shows
    property var way: [{ view: "home" }]
    readonly property var here: way[way.length - 1]
    readonly property var before: way.length > 1 ? way[way.length - 2] : null
    function go(to) { way = way.concat([to]) }
    function back() { if (way.length > 1) way = way.slice(0, -1); else if (home.query !== "") home.query = "" }
    function goHome() { home.query = ""; way = [{ view: "home" }]; home.focusField() }
    function openPage(id) { if (Pages.byId(id)) go({ view: "page", id: id }) }
    readonly property string backName: !before ? "" : before.view === "page" ? (Pages.byId(before.id) || {}).q || "" : before.view === "home" ? (home.query !== "" ? qsTr("Search") : qsTr("Help")) : before.name

    // What F1, a question mark or a later start asks for
    function openAbout(what) {
        const i = what.indexOf(":"), kind = what.slice(0, i), rest = what.slice(i + 1)
        home.query = ""
        if (kind === "find") {
            if (Pages.byId(rest)) { way = [{ view: "home" }, { view: "page", id: rest }]; return }
            way = [{ view: "home" }]
            home.query = rest
            home.focusField()
            return
        }
        const l = kind === "app" ? Pages.about(rest) : kind === "page" ? Pages.about(what) : []
        if (!l.length) { goHome(); return }
        const it = kind === "page" ? CpItems.byId(rest.split("/")[0]) : null
        const name = it ? it.label : Help.app(rest).name
        const list = { view: "about", id: what, name: name }
        way = l.length === 1 ? [{ view: "home" }, { view: "page", id: l[0].id }] : [{ view: "home" }, list]
    }
    Connections { target: Help; function onRequest(about) { win.openAbout(about) } }
    Component.onCompleted: if (Help.about() !== "") openAbout(Help.about()); else home.focusField()

    // "Show me on my screen": the shell draws the ring and his card; Help steps aside
    function showMe(id, step) {
        if (Help.showMe(id, step)) WindowControl.minimize(win)
        else say(qsTr("The desktop isn’t answering, so nothing can be shown just now."))
    }
    function tour() {
        if (Help.startTour()) WindowControl.minimize(win)
        else say(qsTr("The desktop isn’t answering, so the tour can’t start just now."))
    }
    function ask(question) {
        if (!Help.askProfessor(question)) say(qsTr("The desktop isn’t answering just now."))
    }
    property string message: ""
    function say(text) { message = text; messageTimer.restart() }
    Timer { id: messageTimer; interval: 6000; onTriggered: win.message = "" }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequences: ["Alt+Left", "Escape"]; onActivated: win.back() }
    Shortcut { sequences: ["Ctrl+F", "Ctrl+L"]; onActivated: win.goHome() }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        Panel {
            id: panel
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: frame.width - 2 * frame.gap
            height: frame.height - y - frame.gap

            HomeView {
                id: home
                anchors.fill: parent
                visible: win.here.view === "home"
                host: win
            }
            Loader {
                anchors.fill: parent
                active: win.here.view === "topic" || win.here.view === "about"
                sourceComponent: QuestionList { host: win; what: win.here }
            }
            Loader {
                anchors.fill: parent
                active: win.here.view === "page"
                sourceComponent: PageView { host: win; page: Pages.byId(win.here.id) }
            }
        }

        Rectangle {
            visible: win.message !== ""
            anchors.horizontalCenter: panel.horizontalCenter
            anchors.bottom: panel.bottom; anchors.bottomMargin: 20
            width: Math.min(panel.width - 40, words.implicitWidth + 28); height: words.implicitHeight + 16
            radius: win.t.appRadius === 0 ? 0 : 8
            color: Theme.dark ? "#F4F4F5" : win.t.style === "mono" ? win.t.cSolid : "#1E293B"
            border.width: win.t.style === "mono" ? 1 : 0; border.color: Theme.c.text
            Text {
                id: words
                anchors.centerIn: parent
                width: Math.min(implicitWidth, panel.width - 68); wrapMode: Text.Wrap
                text: win.message
                color: Theme.dark ? "#18181B" : win.t.style === "mono" ? Theme.c.text : "#FFFFFF"
                font.family: win.t.font; font.pixelSize: Theme.fs(13)
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }
}
