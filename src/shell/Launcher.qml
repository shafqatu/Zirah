import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The launcher: search, then a grid of apps. Super opens and closes it;
// Super+Space and Super+S open it straight into search (canvas board Search;
// SearchView.qml), which finds apps, settings, sums and the person's files by
// name and by what's in them (Zirah's own index, zirah-search). Typing
// switches to search; Enter opens the picked row; Esc closes. When what's
// typed reads like a question and the built-in assistant is on, "Ask Professor"
// comes first (canvas board AIDesktop "Ask Professor"): Tab or a click hands
// the words to Ask Professor; Enter still opens the top row. Searching never
// involves the assistant.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    // The surface is as wide as search's card; the app grid's card is
    // narrower, in the middle of it (only the card takes the pointer)
    width: searchW
    readonly property int appsW: 740
    // (a little larger with search by meaning on: photos, and why each was
    // found; decided while it's closed, as the surface only grows then)
    property bool roomy: false
    Connections {
        target: Search
        function onStatusChanged() {
            if (!win.open) win.roomy = Search.byMeaning
            // Typed faster than the first answer about search came: ask by meaning now
            else if (Search.byMeaning && win.query.trim() !== "" && !Search.meaningBusy && !(Search.meaning || {}).state) win.ask()
        }
    }
    readonly property int searchW: Math.min(roomy ? 1064 : 1020, (screen ? screen.width : 1280) - 40)
    readonly property int cardW: searching ? searchW : appsW
    readonly property int cardX: Math.round((width - cardW) / 2)
    // Search's card: a fixed height, between the top bar and the dock
    readonly property int searchH: Math.max(420, Math.min(roomy ? 700 : 600, (screen ? screen.height : 900) - 28 - 90 - 24))
    // The surface only grows, and only while off the screen (see Popup.qml). The
    // visible card follows the content, so a short result list leaves a
    // transparent, click-through strip under the card.
    readonly property int contentH: searching ? searchH : content.implicitHeight + 36
    height: Math.max(400, searchH)
    onContentHChanged: { if (!(open && visible) && contentH > height) height = contentH; updateInput() }
    readonly property var t: Theme.t
    property string query: ""
    property int selected: 0
    property var overlay: null          // Overlay.qml (kept for symmetry with the dock)

    // On the screen only while open (Presence.qml, see Popup.qml)
    visible: false
    readonly property bool open: Shell.openPanel === "launcher"
    readonly property bool sized: width > 1 && height > 1
    property double shownAt: 0
    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop, 0, Layer.KeyboardNone, "zirah-launcher", 28)
        updateInput()
        presence.ready = true
    }
    Presence { id: presence; window: win; shown: win.open; onBeforeShow: { Layer.setLayer(win, Guide.busy ? Layer.Top : Layer.Overlay); if (win.contentH > win.height) win.height = win.contentH } }
    function updateInput() {
        // While the app menu is open it may hang below the card: take the whole surface
        if (open && appMenu.visible) Layer.setInputRect(win, 0, 0, width, height)
        else if (open) Layer.setInputRect(win, cardX, 0, cardW, Math.min(height, contentH))
        else Layer.setInputRect(win, 0, 0, 1, 1)
        Layer.setKeyboard(win, open ? Layer.KeyboardOnDemand : Layer.KeyboardNone)
    }
    onOpenChanged: {
        if (!open && contentH > height) height = contentH
        if (open) {
            mode = searchNext ? "search" : "apps"
            searchNext = false
            clearPicked()
            like = likeNext ? { path: likeNext, name: likeNext.split("/").pop(), picture: /\.(jpe?g|png|webp|heic|heif|avif|gif|bmp|tiff?|svg|jxl)$/i.test(likeNext) } : null
            likeNext = ""
            Search.loadStatus()
            Search.warm()
            if (mode === "search") Search.loadRecent()
        }
        updateInput()
        if (open) { query = ""; selected = 0; search.text = ""; if (like) ask(); flick.contentY = 0; Qt.callLater(() => search.forceActiveFocus()); shownAt = Date.now(); repaint.kick() }
        else { Search.clear(); searchView.filtersOpen = false }
    }
    onSearchingChanged: updateInput()
    onCardWChanged: updateInput()
    // Super+Space, Super+S: straight into search; again, while searching: closed
    Connections {
        target: Shell
        function onSearchRequested() {
            if (win.open && win.mode === "search") { Shell.closePanels(); return }
            if (win.open) { win.mode = "search"; Search.loadRecent(); search.forceActiveFocus(); return }
            win.searchNext = true
            Shell.openPanel = "launcher"
        }
        // "Find Similar" in Files and Pictures, or a file dropped on the box
        function onSimilarRequested(path) {
            if (win.open) { win.findSimilar(path); return }
            win.searchNext = true
            win.likeNext = path
            Shell.openPanel = "launcher"
        }
    }

    // ---- search ----
    // "apps": the grid until something is typed; "search": search's list even when empty (recent things)
    property string mode: "apps"
    property bool searchNext: false
    readonly property bool searching: mode === "search" || query.trim() !== "" || pickedChips.length > 0 || like !== null
    // Search by meaning (src/meaning): a file in the field, for others like it
    // ({path, name, picture}), and the words' own time ("from March") left out
    property var like: null
    property string likeNext: ""
    property bool anyTime: false
    property int meaningLimit: 24
    function findSimilar(path) {
        like = { path: path, name: path.split("/").pop(), picture: /\.(jpe?g|png|webp|heic|heif|avif|gif|bmp|tiff?|svg|jxl)$/i.test(path) }
        clearPicked()
        mode = "search"
        if (search.text !== "") search.text = ""
        else ask()
        search.forceActiveFocus()
    }
    function dropLike() { like = null; Search.forgetMeaning(); ask(); search.forceActiveFocus() }
    // Filters picked (Tab) or typed ("kind:pdf" turns into a chip)
    property var pickedKinds: []
    property string pickedWhen: ""
    property string pickedWhere: ""
    property var pickedTyped: []          // [{text: "kind:pdf", label: "PDF"}]
    readonly property var pickedChips: {
        const out = pickedTyped.map(c => ({ label: c.label, what: "typed", value: c.text }))
        for (const k of pickedKinds) out.push({ label: ({ document: qsTr("Documents"), pdf: qsTr("PDF"), picture: qsTr("Pictures"), music: qsTr("Music"), video: qsTr("Videos"),
                                                          sheet: qsTr("Spreadsheets"), folder: qsTr("Folders"), app: qsTr("Apps"), setting: qsTr("Settings") })[k] || k, what: "kind", value: k })
        if (pickedWhen) out.push({ label: ({ today: qsTr("Today"), week: qsTr("This week"), month: qsTr("This month") })[pickedWhen] || pickedWhen.replace("year:", ""), what: "when", value: pickedWhen })
        if (pickedWhere) out.push({ label: qsTr("in %1").arg(pickedWhere), what: "where", value: pickedWhere })
        return out
    }
    readonly property string fullQuery: (pickedTyped.map(c => c.text).join(" ") + " " + query).trim()
    // Kinds picked or typed (kind:pdf), for Narrow it down's choices
    readonly property var allKinds: pickedKinds.concat(pickedTyped.filter(c => c.kind === "kind").map(c => c.value))
    function clearPicked() { pickedKinds = []; pickedWhen = ""; pickedWhere = ""; pickedTyped = [] }
    function setKinds(list) { pickedKinds = list; ask() }
    function toggleKind(k) { const l = pickedKinds.slice(); const i = l.indexOf(k); if (i >= 0) l.splice(i, 1); else l.push(k); pickedKinds = l; ask() }
    function setWhen(w) { pickedWhen = w; ask() }
    function setWhere(w) { pickedWhere = w; ask() }
    function removeChip(c) {
        if (c.what === "typed") pickedTyped = pickedTyped.filter(x => x.text !== c.value)
        else if (c.what === "kind") pickedKinds = pickedKinds.filter(x => x !== c.value)
        else if (c.what === "when") pickedWhen = ""
        else if (c.what === "where") pickedWhere = ""
        ask()
    }
    function removeLastChip() { const c = pickedChips; if (c.length) removeChip(c[c.length - 1]) }
    function ask() {
        if (like !== null) {
            // Only what's like it: nothing is looked for by its exact words
            if (Object.keys(Search.results || {}).length) Search.clear()
            Search.askSimilar(like.path, query.trim())
            return
        }
        // Worked out here, not read from fullQuery: in onQueryChanged that
        // binding may not have caught up yet (it asked for the words before the last key)
        const words = (pickedTyped.map(c => c.text).join(" ") + " " + query).trim()
        if (!(mode === "search" || words !== "" || pickedChips.length > 0)) return
        if (words === "" && pickedKinds.length === 0 && !pickedWhen && !pickedWhere) { Search.clear(); Search.loadRecent(); return }
        Search.query(words, { kinds: pickedKinds, when: pickedWhen, where: pickedWhere, limit: 6 })
        Search.askMeaning(query.trim() === "" ? "" : words, { kinds: pickedKinds, when: pickedWhen, where: pickedWhere, limit: meaningLimit, anyTime: anyTime })
    }
    onQueryChanged: { anyTime = false; meaningLimit = 24; ask() }
    // Typed filters become chips once the service has read them
    Connections {
        target: Search
        function onResultsChanged() {
            const r = Search.results || {}
            if (!r.chips || r.query !== win.fullQuery) return
            let text = search.text, typed = win.pickedTyped.slice(), changed = false
            for (const c of r.chips) {
                if (!c.text || typed.some(t => t.text === c.text)) continue
                const at = text.indexOf(c.text)
                if (at < 0) continue
                text = (text.slice(0, at) + text.slice(at + c.text.length)).replace(/\s+/g, " ").replace(/^\s/, "")
                typed.push({ text: c.text, label: c.label, kind: c.kind, value: c.value })
                changed = true
            }
            if (changed) { win.pickedTyped = typed; search.text = text }
        }
    }
    // A word in the field's corner ("Copied 561")
    property string flashText: ""
    function flash(text) { flashText = text; flashTimer.restart() }
    Timer { id: flashTimer; interval: 1800; onTriggered: win.flashText = "" }
    onWidthChanged: updateInput()
    onHeightChanged: updateInput()
    onActiveChanged: if (!active && open && Date.now() - shownAt > 400) Shell.closePanels()

    readonly property var results: {
        if (searching) return []
        const q = Say.fold(query.trim())   // as search compares text: Urdu and Arabic letter forms alike
        const all = Shell.apps
        // Web apps (Control Panel › Web Apps, Make App) come after the other apps
        if (q === "") return all.filter(a => !win.isSite(a)).concat(all.filter(a => win.isSite(a)))
        const starts = [], contains = [], called = []
        for (const a of all) {
            const name = Say.fold(a.name)
            if (name.startsWith(q)) starts.push(a)
            else if (name.indexOf(q) >= 0 || Say.fold(a.comment || "").indexOf(q) >= 0 || a.id.toLowerCase().indexOf(q) >= 0) contains.push(a)
            else if (q.length > 2 && a.keywords.some(k => Say.fold(k).startsWith(q))) called.push(a)
        }
        return starts.concat(contains, called)
    }
    onResultsChanged: selected = 0
    function isSite(a) { return a.id.startsWith("org.zirah.Site.") }

    // Ask Professor: only while the assistant is on and has a model
    readonly property bool askShown: Ai.present && Ai.on && !["nomodel", "off"].includes(Ai.status.state || "off")
                                     && AiShell.looksLikeQuestion(query)
    readonly property string aiModel: {
        for (const m of (Ai.status.models || [])) if (m.id === Ai.status.model) return m.name
        return ""
    }
    // The box the professor underlines (GuideHost.qml)
    readonly property Item guideField: searchField
    // Pictures (zirah-shell's ZIRAH_SHELL_PICTURE_TYPE) and the tour's "Do it for me": words in the search field
    function typeText(text) { search.text = text }
    // His card takes it, and carries on in a window if wanted (ProfessorPanel.qml)
    function askZirah() {
        if (!askShown) return
        const q = query.trim()
        Shell.closePanels()
        Guide.asked(q)
    }
    function enter(ctrl) {
        if (searching) {
            const c = searchView.current
            if (c) searchView.activate(c, ctrl)
            else if (askShown) askZirah()
            return
        }
        if (results.length === 0 && askShown) askZirah()
        else start(selected)
    }

    // Rows of the grid; more than fit between the top bar and the dock scroll
    // (wheel, arrow keys). 28: the launcher's top margin; 150: the search field
    // and the card's edges; 90: the dock
    readonly property int rowH: 56 + 8 + 20 + 24 + 4
    readonly property int rows: Math.ceil(results.length / 6)
    readonly property int maxRows: Math.max(2, Math.floor(((screen ? screen.height : 900) - 28 - 150 - 90) / rowH))
    onSelectedChanged: {
        const top = Math.floor(selected / 6) * rowH
        if (top < flick.contentY) flick.contentY = top
        else if (top + rowH > flick.contentY + flick.height) flick.contentY = top + rowH - flick.height
    }

    property string menuApp: ""
    function openAppMenu(appId, x, y) {
        menuApp = appId
        const pinned = Shell.pinned.indexOf(appId) >= 0
        const running = Shell.windows.some(w => w.app === appId)
        const list = [{ id: "open", label: running ? qsTr("New window") : qsTr("Open") },
                      { id: "pin", label: pinned ? qsTr("Remove from dock") : qsTr("Keep in dock") }]
        if (!appId.startsWith("org.zirah.") || appId.startsWith("org.zirah.Site.")) list.push({ separator: true }, { id: "uninstall", label: appId.startsWith("org.zirah.Site.") ? qsTr("Remove…") : qsTr("Uninstall…") })
        appMenu.openAt(x, y, list)
    }

    function start(index) {
        if (index < 0 || index >= results.length) return
        Search.noteUsed("app", results[index].id, results[index].name, "")
        Shell.launch(results[index].id)
        Shell.closePanels()
    }

    Item {
    id: all
    anchors.fill: parent
    opacity: win.open && win.sized ? 1 : 0   // not "visible": see Popup.qml
    // (its own see-through, Desktop & Dock › All apps, not the windows' one)
    Glass { kind: "pop"; fill: Theme.t.popBg; see: Theme.gridSee; x: win.cardX; y: 0; width: win.cardW; height: Math.min(parent.height, win.contentH) }
    Repainter { id: repaint }
    DropArea {
        x: win.cardX; width: win.cardW; height: Math.min(parent.height, win.contentH)
        enabled: Search.byMeaning
        keys: ["text/uri-list"]
        onDropped: (ev) => {
            const url = ev.hasUrls && ev.urls.length ? ev.urls[0].toString() : ""
            if (!url.startsWith("file://")) return
            ev.accept(Qt.CopyAction)
            win.findSimilar(decodeURIComponent(url.substring(7)))
        }
    }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    Column {
        id: content
        x: win.cardX + 18; y: 18
        width: win.cardW - 36
        spacing: 0

        // Search field
        Glass {
            id: searchField
            kind: "field"
            width: parent.width; height: 46
            shadow: false
            radius: win.t.popRadius > 0 ? 7 : 0
            Row {
                anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14
                spacing: 10
                Item {
                    width: 18; height: parent.height
                    Rectangle { x: 1; y: 14; width: 11; height: 11; radius: 5.5; color: "transparent"; border.width: 2; border.color: win.t.fieldText }
                    Rectangle { x: 10.5; y: 23; width: 6; height: 2; radius: 1; rotation: 45; color: win.t.fieldText }
                }
                // The file others should be like ("Find Similar"), before the words about it
                Rectangle {
                    id: likeChip
                    visible: win.like !== null
                    readonly property var m: win.like && Search.meaning.path === win.like.path ? Search.meaning : ({})
                    readonly property string small: m.thumbData || m.thumb || ""
                    anchors.verticalCenter: parent.verticalCenter
                    width: visible ? likeRow.width + 24 : 0; height: 32
                    radius: win.t.popRadius > 0 ? 7 : 0
                    color: win.t.style === "mono" ? "#FFFFFF" : searchView.meaningSoft
                    border.width: 1; border.color: win.t.style === "mono" ? "#000000" : Qt.alpha(searchView.meaningInk, 0.4)
                    Row {
                        id: likeRow
                        x: 4; anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Item {
                            width: 26; height: 26
                            RoundPicture { id: likeThumb; anchors.fill: parent; source: likeChip.small; radius: win.t.popRadius > 0 ? 5 : 0 }
                            SearchBadge { anchors.centerIn: parent; visible: !likeThumb.ready; size: 24; name: win.like ? win.like.name : ""; filter: win.like && win.like.picture ? "picture" : "document" }
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, 180); elide: Text.ElideMiddle
                            text: win.like ? win.like.name : ""
                            color: win.t.style === "mono" ? "#000000" : searchView.meaningInk; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                    }
                    Text { x: parent.width - 15; anchors.verticalCenter: parent.verticalCenter; text: "×"; color: win.t.muted; font.pixelSize: Theme.fs(13) }
                    MouseArea {
                        id: likeMouse
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        hoverEnabled: true
                        Accessible.role: Accessible.Button; Accessible.name: qsTr("Stop looking for what’s like %1").arg(win.like ? win.like.name : "")
                        onClicked: win.dropLike()
                    }
                    HoverTip { target: likeChip; hovered: likeMouse.containsMouse; text: qsTr("Remove") }
                }
                // Filters picked or typed, as chips before the words
                Repeater {
                    model: win.pickedChips
                    delegate: Rectangle {
                        id: pickedChip
                        required property var modelData
                        anchors.verticalCenter: parent.verticalCenter
                        width: chipText.implicitWidth + 30; height: 26
                        radius: win.t.popRadius > 0 ? 13 : 0
                        color: win.t.style === "mono" ? "#FFFFFF" : Qt.alpha(win.t.accent, 0.13)
                        border.width: 1; border.color: win.t.style === "mono" ? "#000000" : Qt.alpha(win.t.accent, 0.5)
                        Text { id: chipText; x: 10; anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: win.t.style === "mono" ? "#000000" : win.t.accent; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { x: parent.width - 15; anchors.verticalCenter: parent.verticalCenter; text: "×"; color: win.t.muted; font.pixelSize: Theme.fs(13) }
                        MouseArea {
                            id: chipMouse
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            hoverEnabled: true
                            Accessible.role: Accessible.Button; Accessible.name: pickedChip.modelData.label + ": " + qsTr("Remove")
                            onClicked: { win.removeChip(pickedChip.modelData); search.forceActiveFocus() }
                        }
                        HoverTip { target: pickedChip; hovered: chipMouse.containsMouse; text: qsTr("Remove") }
                    }
                }
                TextInput {
                    id: search
                    width: parent.width - 28 - chipsWidth - (onlyHere.visible ? onlyHere.width + 10 : 0); height: parent.height
                    readonly property real chipsWidth: { let w = win.like !== null ? likeChip.width + 10 : 0; for (const c of win.pickedChips) w += c.label.length * 7 + 40; return w }
                    verticalAlignment: TextInput.AlignVCenter
                    color: win.t.fieldText
                    font.family: win.t.font; font.pixelSize: Theme.fs(16)
                    clip: true
                    onTextChanged: win.query = text
                    Keys.onEscapePressed: { if (searchView.filtersOpen) searchView.filtersOpen = false; else Shell.closePanels() }
                    // Enter opens the top app (in search: the picked row); with nothing found, a question goes to Ask Professor.
                    // Once per press: a held Enter's repeats (or a slow machine's late release) started Terminal six times
                    Keys.onReturnPressed: (ev) => { if (!ev.isAutoRepeat && win.open) win.enter((ev.modifiers & Qt.ControlModifier) !== 0) }
                    Keys.onEnterPressed: (ev) => { if (!ev.isAutoRepeat && win.open) win.enter((ev.modifiers & Qt.ControlModifier) !== 0) }
                    Keys.onTabPressed: (ev) => { if (win.askShown) win.askZirah(); else if (win.searching) searchView.filtersOpen = !searchView.filtersOpen; ev.accepted = true }
                    // (in the photos found, once the caret has nowhere to go)
                    Keys.onRightPressed: (ev) => { if (win.searching) ev.accepted = search.cursorPosition === search.length && searchView.sideways(1); else win.selected = Math.min(win.results.length - 1, win.selected + 1) }
                    Keys.onLeftPressed: (ev) => { if (win.searching) ev.accepted = search.cursorPosition === search.length && searchView.sideways(-1); else win.selected = Math.max(0, win.selected - 1) }
                    Keys.onDownPressed: { if (win.searching) searchView.move(1); else win.selected = Math.min(win.results.length - 1, win.selected + 6) }
                    Keys.onUpPressed: { if (win.searching) searchView.move(-1); else win.selected = Math.max(0, win.selected - 6) }
                    Keys.onPressed: (ev) => { if (ev.key === Qt.Key_Backspace && search.text === "" && win.pickedChips.length) { win.removeLastChip(); ev.accepted = true } else if (ev.key === Qt.Key_Backspace && search.text === "" && win.like !== null) { win.dropLike(); ev.accepted = true } }
                    Text {
                        visible: search.text === ""
                        anchors.verticalCenter: parent.verticalCenter
                        text: win.like !== null ? (win.like.picture ? qsTr("Add words if you like, such as “but in the snow”") : qsTr("Add words if you like"))
                              : win.mode === "search" || win.searching ? qsTr("Search apps, settings, files and what’s in them") : qsTr("Search apps, settings and files")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(16)
                    }
                }
                // Search never goes online; a word when something was copied
                Rectangle {
                    id: onlyHere
                    visible: win.searching
                    anchors.verticalCenter: parent.verticalCenter
                    width: onlyText.implicitWidth + 22; height: 22
                    radius: win.t.popRadius > 0 ? 11 : 0
                    color: win.t.style === "mono" ? "#FFFFFF" : (win.flashText ? Qt.alpha(win.t.accent, 0.14) : Qt.alpha("#16A34A", 0.12))
                    border.width: win.t.style === "mono" ? 1 : 0; border.color: "#000000"
                    Text {
                        id: onlyText
                        anchors.centerIn: parent
                        text: win.flashText || qsTr("On this computer only")
                        color: win.t.style === "mono" ? "#000000" : (win.flashText ? win.t.accent : (win.t.dark ? "#4ADE80" : "#15803D"))
                        font.family: win.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                    }
                }
            }
        }

        // Search: the list and the preview (SearchView.qml). A picture or a
        // document dropped on the box: what's like it
        Item { visible: win.searching; width: 1; height: 12 }
        SearchView {
            id: searchView
            visible: win.searching
            width: parent.width
            height: win.searchH - 36 - 46 - 12
            launcher: win
        }

        // Ask Professor, first when the words read like a question
        Item { visible: win.askShown && !win.searching; width: 1; height: 10 }
        Rectangle {
            id: askRow
            visible: win.askShown && !win.searching
            width: parent.width
            height: 54
            radius: win.t.popRadius > 0 ? 8 : 0
            color: askMouse.containsMouse ? Qt.tint(AiLook.soft, Qt.alpha(AiLook.hue, AiLook.mono ? 0 : 0.05)) : AiLook.soft
            border.width: AiLook.mono ? 2 : 1
            border.color: AiLook.line
            Rectangle {
                x: 12; anchors.verticalCenter: parent.verticalCenter
                width: 34; height: 34
                radius: win.t.popRadius > 0 ? 8 : 0
                color: "transparent"
                Image {
                    anchors.fill: parent
                    source: askRow.visible ? "file:///usr/share/zirah/professor/face-" + (AiLook.mono ? "pen" : "ink") + ".webp" : ""
                    sourceSize: Qt.size(34 * Screen.devicePixelRatio, 34 * Screen.devicePixelRatio)
                    smooth: true; mipmap: true
                }
            }
            Column {
                x: 58; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 58 - tabKey.width - 24
                spacing: 1
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: qsTr("Ask Professor: “%1”").arg(win.query.trim())
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: win.aiModel !== "" ? qsTr("He answers or does it here, with %1 · nothing leaves this computer").arg(win.aiModel)
                                             : qsTr("He answers or does it here · nothing leaves this computer")
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Rectangle {
                id: tabKey
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                width: tabText.implicitWidth + 14; height: 22
                radius: win.t.popRadius > 0 ? 5 : 0
                color: "transparent"
                border.width: 1; border.color: AiLook.divider
                Text { id: tabText; anchors.centerIn: parent; text: qsTr("Tab"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
            }
            MouseArea {
                id: askMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Ask Professor: %1").arg(win.query.trim())
                onClicked: win.askZirah()
            }
        }

        // (nothing between Ask Professor and its hints when no app matches)
        readonly property bool askOnly: win.askShown && win.results.length === 0
        Item { visible: !content.askOnly && !win.searching; width: 1; height: 16 }
        Text {
            visible: !content.askOnly && !win.searching
            x: 4
            text: win.query.trim() === "" ? qsTr("All apps") : (win.results.length === 0 ? "" : qsTr("Results"))
            color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
        }
        Item { visible: !content.askOnly && !win.searching; width: 1; height: 6 }

        Flickable {
            id: flick
            visible: !win.searching
            width: parent.width
            // (a row less when Ask Professor comes first, so the card doesn't outgrow its surface)
            height: Math.min(win.rows, win.maxRows - (win.askShown ? 1 : 0)) * win.rowH - (win.rows > 0 ? 4 : 0)
            contentHeight: grid.height
            clip: true
            interactive: false      // a press drags an app (onto the dock's Trash), not the list
            boundsBehavior: Flickable.StopAtBounds
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (ev) => {
                    const step = ev.pixelDelta.y !== 0 ? ev.pixelDelta.y : ev.angleDelta.y / 120 * win.rowH / 2
                    flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - step))
                }
            }
            // Where the list is, when it doesn't all fit
            Rectangle {
                parent: flick
                visible: flick.contentHeight > flick.height + 1
                x: flick.width - 3; width: 3; radius: 1.5
                y: flick.height * flick.contentY / flick.contentHeight
                height: flick.height * flick.height / flick.contentHeight
                color: win.t.muted; opacity: 0.5
            }
        Grid {
            id: grid
            width: flick.width
            columns: 6
            columnSpacing: 4; rowSpacing: 4
            Repeater {
                model: win.results
                delegate: Item {
                    id: cell
                    required property var modelData
                    required property int index
                    width: (grid.width - 5 * 4) / 6
                    height: 56 + 8 + 20 + 24
                    Rectangle {
                        anchors.fill: parent
                        radius: win.t.popRadius > 0 ? 7 : 0
                        color: cell.index === win.selected ? win.t.press : (cellMouse.containsMouse ? win.t.hover : "transparent")
                    }
                    Column {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 12
                        spacing: 8
                        AppTile { id: cellTile; appId: cell.modelData.id; icon: cell.modelData.icon; badge: cell.modelData.boxLetter || ""; badgeColor: cell.modelData.boxHue || "#64748B"; size: 56; anchors.horizontalCenter: parent.horizontalCenter }
                        Text {
                            width: cell.width - 8
                            horizontalAlignment: Text.AlignHCenter
                            text: cell.modelData.name
                            color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                            elide: Text.ElideRight
                        }
                    }
                    // Drag it onto the dock's Trash to uninstall it
                    AppDrag { id: cellDrag; appId: cell.modelData.id; source: cellTile; active: cellMouse.drag.active }
                    MouseArea {
                        id: cellMouse
                        anchors.fill: parent; hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        drag.target: cellDrag
                        drag.threshold: 14
                        onPressed: (ev) => { if (ev.button === Qt.LeftButton) cellDrag.prepare() }
                        onEntered: win.selected = cell.index
                        onClicked: (ev) => {
                            if (ev.button !== Qt.RightButton) { win.start(cell.index); return }
                            // The menu opens inside the launcher's own surface: another
                            // surface on the same layer could end up underneath it
                            const p = cellMouse.mapToItem(appMenu, ev.x, ev.y)
                            win.openAppMenu(cell.modelData.id, p.x, p.y)
                        }
                    }
                }
            }
        }
        }
        Text {
            visible: win.results.length === 0 && !win.askShown && !win.searching
            width: parent.width; height: 70
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            text: qsTr("No matches for “%1”").arg(win.query)
            color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
        }
        // What Enter and Tab do, while Ask Professor shows
        Item { visible: win.askShown && !win.searching; width: 1; height: 8 }
        Rectangle { visible: win.askShown && !win.searching; width: parent.width; height: 1; color: AiLook.divider }
        Item {
            visible: win.askShown && !win.searching
            width: parent.width; height: 26
            Row {
                x: 4; anchors.verticalCenter: parent.verticalCenter
                spacing: 14
                Text {
                    textFormat: Text.StyledText
                    text: win.results.length > 0 ? qsTr("<b>Enter</b> opens %1").arg(win.results[win.selected] ? win.results[win.selected].name : "") : qsTr("<b>Enter</b> asks the professor")
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
                }
                Text { textFormat: Text.StyledText; text: qsTr("<b>Tab</b> asks the professor"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
            }
            Text {
                anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Ask Professor comes first only when the words read like a question")
                color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
                elide: Text.ElideLeft
                width: Math.min(implicitWidth, parent.width - 260)
            }
        }
    }
    ContextMenu {
        id: appMenu
        anchors.fill: parent
        onVisibleChanged: win.updateInput()
        onClosed: if (win.open) search.forceActiveFocus()
        onChosen: (id) => {
            if (id === "open") { Shell.launch(win.menuApp); Shell.closePanels() }
            else if (id === "pin") Shell.togglePinned(win.menuApp)
            else if (id === "uninstall") Uninstall.ask(win.menuApp, "launcher")
        }
    }
    }
}
