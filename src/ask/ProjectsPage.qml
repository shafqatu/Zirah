import QtQuick
import Zirah.Ui

// Projects (board AIWindowMore "Projects"): chats that share instructions and
// files. The list of them, and one project: its instructions (every chat in
// it starts with them), its files (read here, kept sealed with the project:
// one too long to read whole gives only the parts that match each question),
// its chats, and what the professor reads for each question.
Item {
    id: page
    property var host: null
    property string openId: ""
    readonly property var list: AiHistory.projects
    readonly property var p: list.find(x => x.id === openId) || null
    onPChanged: if (openId !== "" && p === null) openId = ""
    property bool creating: false
    property string newHue: Look.hues[0]

    // Which files are read whole, which give their matching parts (as fitting.h
    // shares the room: the smallest first)
    function fitOf(files, room) {
        const order = files.map((f, i) => ({ i: i, n: f.chars || 0 })).sort((a, b) => a.n - b.n)
        const out = files.map(() => "whole")
        let left = room, remaining = order.length
        const total = order.reduce((a, o) => a + o.n, 0)
        if (total <= room) return out
        for (const o of order) {
            const share = left / remaining
            if (o.n <= share) { left -= o.n; out[o.i] = "whole" }
            else { left -= share; out[o.i] = share < 200 ? "none" : "parts" }
            --remaining
        }
        return out
    }
    readonly property var fits: p ? fitOf(p.files || [], host && host.chat ? host.chat.fileRoom - 1500 : 12000) : []
    readonly property var chats: p ? AiHistory.chats.filter(c => c.project === p.id) : []

    function save(patch) { saveTo(p, patch) }
    function saveTo(q, patch) {
        if (!q) return
        const id = AiHistory.saveProject(Object.assign({ id: q.id, name: q.name, about: q.about || "", hue: q.hue || "",
                                                         instructions: q.instructions || "", files: (q.files || []).map(f => ({ name: f.name, kind: f.kind, kindWord: f.kindWord,
                                                                                                                                bytes: f.bytes, pages: f.pages, partWord: f.partWord })) }, patch))
        if (id === "") host.toast(qsTr("The project couldn’t be saved: is your keyring open?"))
    }
    // The instructions box holds one project's instructions (insFor). They are
    // saved 600 ms after the last key, on leaving the box, the project or the
    // page, and before "New chat in …" starts a chat with them.
    property string insFor: ""
    function saveInstructions() {
        insTimer.stop()
        const q = insFor === "" ? null : list.find(x => x.id === insFor)
        if (q && ins.text !== (q.instructions || "")) saveTo(q, { instructions: ins.text })
    }
    onOpenIdChanged: {
        saveInstructions()
        const q = list.find(x => x.id === openId)
        insFor = q ? q.id : ""
        ins.text = q ? (q.instructions || "") : ""
    }
    onVisibleChanged: if (!visible) saveInstructions()
    Component.onDestruction: saveInstructions()
    Timer { id: insTimer; interval: 600; onTriggered: page.saveInstructions() }

    // Files to add: read on this computer, then kept with the project
    property var reading: []                // [{name, job}]
    property string readJob: ""
    property var got: []
    function addFiles(paths) {
        const ok = []
        for (const u of paths) {
            const l = Ask.lookFile(String(u))
            if (!l.ok) { host.toast(l.why); continue }
            ok.push(l.path)
        }
        if (!ok.length) return
        reading = ok.map(x => ({ name: x.replace(/^.*\//, "") }))
        got = []
        readJob = Ask.readFiles(ok)
    }
    Connections {
        target: Ask
        function onFileRead(job, index, r) {
            if (job !== page.readJob) return
            if (!r.ok) { page.host.toast(qsTr("%1: %2").arg(r.name || "").arg(r.why || "")); return }
            page.got = page.got.concat([{ name: r.name, kind: r.kind, kindWord: r.kindWord, bytes: r.bytes, pages: r.pages || 0, partWord: r.partWord || "", parts: r.parts }])
        }
        function onFilesRead(job) {
            if (job !== page.readJob) return
            page.readJob = ""
            page.reading = []
            if (!page.p || !page.got.length) return
            const keep = (page.p.files || []).filter(f => !page.got.some(g => g.name === f.name))
                                             .map(f => ({ name: f.name, kind: f.kind, kindWord: f.kindWord, bytes: f.bytes, pages: f.pages, partWord: f.partWord }))
            page.save({ files: keep.concat(page.got) })
            page.got = []
        }
    }
    function removeFile(name) { save({ files: (p.files || []).filter(f => f.name !== name).map(f => ({ name: f.name, kind: f.kind, kindWord: f.kindWord, bytes: f.bytes, pages: f.pages, partWord: f.partWord })) }) }
    function create(name, about) {
        const n = String(name).trim()
        if (n === "") return
        const id = AiHistory.saveProject({ name: n, about: String(about).trim(), hue: newHue, instructions: "", files: [] })
        if (id === "") { host.toast(qsTr("The project couldn’t be made: is your keyring open?")); return }
        creating = false
        openId = id
    }
    function fileLine(f) {
        const parts = []
        if (f.kindWord) parts.push(f.kindWord)
        if ((f.pages || 0) > 1) parts.push(f.partWord === "slide" ? qsTr("%n slides", "", f.pages) : f.partWord === "chapter" ? qsTr("%n chapters", "", f.pages)
                                           : f.partWord === "sheet" ? qsTr("%n sheets", "", f.pages) : qsTr("%n pages", "", f.pages))
        else if (f.kind === "photo") parts.push(qsTr("words read"))
        else parts.push(Ask.bytes(f.bytes || 0))
        return parts.join(" · ")
    }

    // ===================================================================== the list
    Flickable {
        id: listFlick
        visible: page.openId === ""
        anchors.fill: parent
        contentHeight: listCol.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: listCol
            x: (listFlick.width - width) / 2
            y: 26
            width: Math.min(listFlick.width - 56, 860)
            spacing: 16
            Item {
                width: parent.width
                height: 44
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: qsTr("Projects"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
                    Text { text: qsTr("Instructions and files every chat in a project starts with"); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                }
                PushButton {
                    objectName: "newProject"
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    primary: true
                    icon: Look.icons.plus
                    text: qsTr("New project")
                    onClicked: { page.creating = true; page.newHue = Look.hues[page.list.length % Look.hues.length]; newName.input.forceActiveFocus() }
                }
            }
            // A new one
            Rectangle {
                visible: page.creating
                width: parent.width
                height: newCol.implicitHeight + 28
                radius: Look.r
                color: Look.mono ? Look.paper : Look.tile
                border.width: 1; border.color: Look.tileBorder
                Column {
                    id: newCol
                    x: 16; y: 14
                    width: parent.width - 32
                    spacing: 10
                    Text { text: qsTr("New project"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Field { id: newName; objectName: "newProjectName"; width: parent.width; placeholder: qsTr("Its name, e.g. Garden"); name: qsTr("Project name"); onAccepted: page.create(newName.text, newAbout.text)
                            spellcheck: true; spellField: "ask/projects"; spellPlace: qsTr("Ask Professor’s projects"); spellApp: "Ask Professor" }
                    Field { id: newAbout; objectName: "newProjectAbout"; width: parent.width; placeholder: qsTr("A line about it (if you like)"); name: qsTr("About the project"); onAccepted: page.create(newName.text, newAbout.text)
                             spellcheck: true; spellField: "ask/projects"; spellPlace: qsTr("Ask Professor’s projects"); spellApp: "Ask Professor" }
                    Row {
                        spacing: 8
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Colour"); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); rightPadding: 4 }
                        Repeater {
                            model: Look.hues
                            delegate: Rectangle {
                                id: swatch
                                required property var modelData
                                width: 22; height: 22; radius: Look.square ? 0 : 11
                                color: modelData
                                border.width: page.newHue === modelData ? 3 : 0
                                border.color: Look.mono ? Look.ink : Look.dark ? "#FFFFFF" : "#0F172A"
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: qsTr("Colour %1").arg(Look.hueName(modelData))
                                Accessible.checked: page.newHue === modelData
                                MouseArea { id: swatchMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.newHue = parent.modelData }
                                HoverTip { target: swatch; hovered: swatchMouse.containsMouse; text: Look.hueName(swatch.modelData) }
                            }
                        }
                    }
                    Row {
                        spacing: 8
                        PushButton { objectName: "createProject"; primary: true; text: qsTr("Make the project"); enabled: newName.text.trim() !== ""; onClicked: page.create(newName.text, newAbout.text) }
                        PushButton { text: qsTr("Cancel"); onClicked: { page.creating = false; newName.text = ""; newAbout.text = "" } }
                    }
                }
            }
            Flow {
                width: parent.width
                spacing: 12
                Repeater {
                    model: page.list
                    delegate: Rectangle {
                        id: pcard
                        required property var modelData
                        objectName: "projectCard"
                        readonly property color hue: modelData.hue || Look.hues[0]
                        width: (listCol.width - 24) / 3
                        height: 128
                        radius: Look.r
                        color: Look.mono ? Look.paper : Look.classic ? Look.tile : Look.rgba(hue, Look.dark ? (pMouse.containsMouse ? 0.24 : 0.16) : (pMouse.containsMouse ? 0.16 : 0.1))
                        border.width: 1
                        border.color: Look.mono ? Look.ink : Look.classic ? Look.tileBorder : Look.rgba(hue, 0.35)
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.name
                        Column {
                            x: 16; y: 16
                            width: parent.width - 32
                            spacing: 6
                            Rectangle {
                                width: 32; height: 32; radius: Look.square ? 0 : 8
                                color: Look.mono ? Look.paper : Look.rgba(pcard.hue, Look.dark ? 0.3 : 0.18)
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 1.8; color: Look.hueInk(pcard.hue); path: Look.icons.folder }
                            }
                            Text { width: parent.width; elide: Text.ElideRight; text: pcard.modelData.name; color: Look.mono ? Look.ink : Look.hueInk(pcard.hue); font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: [pcard.modelData.about || "", (pcard.modelData.chats || 0) === 1 ? qsTr("1 chat") : qsTr("%n chats", "", pcard.modelData.chats || 0), (pcard.modelData.files || []).length === 1 ? qsTr("1 file") : qsTr("%n files", "", (pcard.modelData.files || []).length)].filter(x => x !== "").join(" · ")
                                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        MouseArea { id: pMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.openId = pcard.modelData.id }
                    }
                }
            }
            Text {
                visible: page.list.length === 0 && !page.creating
                width: parent.width
                topPadding: 20
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("No projects yet. A project keeps instructions and files for chats about one thing: a garden, a job hunt, a course.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }

    // ===================================================================== one project
    Flickable {
        id: flick
        visible: page.p !== null
        anchors.fill: parent
        contentHeight: col.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 26; y: 20
            width: flick.width - 52
            spacing: 14
            readonly property color hue: page.p ? (page.p.hue || Look.hues[0]) : Look.hues[0]
            // The project
            Rectangle {
                width: parent.width
                height: 80
                radius: Look.r
                color: Look.mono ? Look.paper : Look.classic ? Look.tile : Look.rgba(col.hue, Look.dark ? 0.18 : 0.12)
                border.width: 1
                border.color: Look.mono ? Look.ink : Look.classic ? Look.tileBorder : Look.rgba(col.hue, 0.35)
                Rectangle {
                    x: 18; anchors.verticalCenter: parent.verticalCenter
                    width: 46; height: 46; radius: Look.square ? 0 : 10
                    color: Look.mono ? Look.paper : Look.rgba(col.hue, Look.dark ? 0.28 : 0.16)
                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                    PathIcon { anchors.centerIn: parent; size: 22; lineWidth: 1.8; color: Look.hueInk(col.hue); path: Look.icons.folder }
                }
                Column {
                    x: 78; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 78 - heroButtons.width - 30
                    Text { width: parent.width; elide: Text.ElideRight; text: page.p ? page.p.name : ""; color: Look.mono ? Look.ink : Look.hueInk(col.hue); font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: page.p ? [page.p.about || "", page.chats.length === 1 ? qsTr("1 chat") : qsTr("%n chats", "", page.chats.length), (page.p.files || []).length === 1 ? qsTr("1 file") : qsTr("%n files", "", (page.p.files || []).length)].filter(x => x !== "").join(" · ") : ""
                        color: Look.ink; opacity: 0.8; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
                Row {
                    id: heroButtons
                    anchors.right: parent.right; anchors.rightMargin: 18; anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    PushButton {
                        objectName: "newChatInProject"
                        primary: true
                        icon: Look.icons.plus
                        text: page.p ? qsTr("New chat in %1").arg(page.p.name) : ""
                        onClicked: { page.saveInstructions(); page.host.newChat(page.p.id) }
                    }
                    IconButton {
                        id: projMore
                        objectName: "projectMenu"
                        anchors.verticalCenter: parent.verticalCenter
                        icon: Look.icons.more; iconSize: 17
                        tip: qsTr("More for this project")
                        onClicked: { const q = projMore.mapToItem(null, projMore.width - 230, projMore.height + 4); page.host.projectMenu(page.p.id, q.x, q.y) }
                    }
                }
            }
            Row {
                width: parent.width
                spacing: 14
                Column {
                    width: (parent.width - 14) * 0.56
                    spacing: 14
                    // Instructions
                    Card {
                        width: parent.width
                        Row {
                            spacing: 8
                            Text { id: insHead; text: qsTr("Instructions"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                            Text { anchors.baseline: insHead.baseline; width: Math.max(0, Math.min(implicitWidth, parent.parent.width - insHead.width - 8)); elide: Text.ElideRight; text: page.p ? qsTr("every chat in %1 starts with them").arg(page.p.name) : ""; color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        Rectangle {
                            width: parent.width
                            height: Math.max(92, ins.implicitHeight + 24)
                            radius: Look.ir
                            color: Theme.c.fieldBg
                            border.width: ins.activeFocus ? 1.5 : 1
                            border.color: ins.activeFocus ? Look.primary : Theme.c.fieldBorder
                            // the frame's edge too: a click anywhere in it starts typing at the end
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.IBeamCursor
                                onPressed: { ins.forceActiveFocus(); ins.cursorPosition = ins.length }
                            }
                            TextEdit {
                                id: ins
                                objectName: "projectInstructions"
                                x: 12; y: 12
                                width: parent.width - 24
                                // the whole frame: a click below the last line still lands in it
                                height: Math.max(implicitHeight, parent.height - 24)
                                wrapMode: TextEdit.Wrap
                                textFormat: TextEdit.PlainText
                                selectByMouse: true
                                color: Theme.c.fieldText
                                font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                                Accessible.name: qsTr("Instructions")
                                onTextChanged: { if (length > 2000) remove(2000, length); insTimer.restart() }
                                onActiveFocusChanged: if (!activeFocus) page.saveInstructions()
                                SpellCheck { field: "ask/projects"; place: qsTr("Ask Professor’s projects"); app: "Ask Professor" }
                                Text {
                                    anchors.fill: parent
                                    visible: ins.text === ""
                                    wrapMode: Text.Wrap
                                    text: qsTr("What the professor should know or do in every chat here, e.g. “I garden in a cold, rainy town. Keep answers practical.”")
                                    color: Look.muted; font: ins.font
                                }
                            }
                        }
                    }
                    // Files
                    Card {
                        width: parent.width
                        Item {
                            id: filesLine
                            width: parent.width
                            height: 30
                            Row {
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 8
                                Text { id: filesHead; text: qsTr("Files"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                                Text { anchors.baseline: filesHead.baseline; width: Math.max(0, Math.min(implicitWidth, filesLine.width - filesHead.width - 8 - addFilesButton.width - 12)); elide: Text.ElideRight; text: qsTr("read on this computer, kept with the project"); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                            PushButton {
                                id: addFilesButton
                                objectName: "projectAddFiles"
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                icon: Look.icons.plus
                                text: qsTr("Add files")
                                fontSize: 12.5
                                enabled: page.readJob === ""
                                onClicked: page.host.pickFiles(page.addFiles)
                            }
                        }
                        Repeater {
                            model: page.p ? (page.p.files || []) : []
                            delegate: Item {
                                id: frow
                                required property var modelData
                                required property int index
                                width: parent.width
                                height: 46
                                readonly property string how: page.fits[index] || "whole"
                                Rectangle { width: parent.width; height: 1; color: Look.line }
                                PathIcon { x: 2; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 1.8; color: Look.mono ? Look.ink : Look.kindLook(frow.modelData).ink; path: Look.kindLook(frow.modelData).icon }
                                Row {
                                    x: 28; anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 28 - pill.width - removeFile.width - 20
                                    spacing: 8
                                    Text { id: fname; width: Math.min(implicitWidth, parent.width * 0.6); elide: Text.ElideMiddle; text: frow.modelData.name; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                    Text { width: parent.width - fname.width - 8; elide: Text.ElideRight; text: page.fileLine(frow.modelData); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                                }
                                Rectangle {
                                    id: pill
                                    anchors.right: removeFile.left; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                                    height: 22; width: pillText.implicitWidth + 16
                                    radius: Look.square ? 0 : 11
                                    readonly property var tone: Look.tone(frow.how === "whole" ? "ok" : frow.how === "parts" ? "warn" : "bad")
                                    color: tone.soft
                                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                    Text {
                                        id: pillText
                                        anchors.centerIn: parent
                                        text: frow.how === "whole" ? qsTr("Read whole") : frow.how === "parts" ? qsTr("Parts that match") : qsTr("No room left")
                                        color: pill.tone.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                    }
                                }
                                IconButton {
                                    id: removeFile
                                    objectName: "projectRemoveFile"
                                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                    icon: Look.icons.x; iconSize: 12; color: Look.muted
                                    tip: qsTr("Take %1 out of the project").arg(frow.modelData.name)
                                    onClicked: page.removeFile(frow.modelData.name)
                                }
                            }
                        }
                        // Being read
                        Repeater {
                            model: page.reading
                            delegate: Item {
                                required property var modelData
                                width: parent.width
                                height: 46
                                Rectangle { width: parent.width; height: 1; color: Look.line }
                                Rectangle {
                                    x: 2; anchors.verticalCenter: parent.verticalCenter
                                    width: 16; height: 16; radius: Look.square ? 0 : 4
                                    color: Look.mono ? Look.ink : Look.primary
                                    SequentialAnimation on opacity {
                                        loops: Animation.Infinite
                                        NumberAnimation { from: 0.25; to: 0.9; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                                        NumberAnimation { from: 0.9; to: 0.25; duration: Theme.durBreath; easing.type: Easing.InOutSine }
                                    }
                                }
                                Text { x: 28; anchors.verticalCenter: parent.verticalCenter; text: qsTr("%1 · reading on this computer…").arg(modelData.name); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                            }
                        }
                        Text {
                            visible: page.p !== null && (page.p.files || []).length === 0 && page.reading.length === 0
                            width: parent.width
                            topPadding: 6
                            wrapMode: Text.Wrap
                            text: qsTr("Files here are read for every chat in the project: notes, a PDF, a spreadsheet, pictures of pages.")
                            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                Column {
                    width: (parent.width - 14) * 0.44
                    spacing: 14
                    // Chats in it
                    Card {
                        width: parent.width
                        Text { text: page.p ? qsTr("Chats in %1").arg(page.p.name) : ""; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                        Repeater {
                            model: page.chats
                            delegate: Rectangle {
                                id: crow
                                required property var modelData
                                objectName: "projectChat"
                                width: parent.width
                                height: 38
                                color: cMouse.containsMouse ? Look.hover : "transparent"
                                Rectangle { width: parent.width; height: 1; color: Look.line }
                                Text { x: 2; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 90; elide: Text.ElideRight; text: crow.modelData.title; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
                                Text { anchors.right: parent.right; anchors.rightMargin: 2; anchors.verticalCenter: parent.verticalCenter; text: page.host ? page.host.when(crow.modelData.t || 0) : ""; color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                                MouseArea { id: cMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.host.openChat(crow.modelData.id) }
                            }
                        }
                        Text {
                            visible: page.chats.length === 0
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: qsTr("No chats here yet.")
                            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    // What the professor reads for each question
                    Card {
                        width: parent.width
                        Text { text: qsTr("What the professor reads for each question"); width: parent.width; wrapMode: Text.Wrap; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                        Flow {
                            width: parent.width
                            spacing: 6
                            Repeater {
                                model: [
                                    { icon: Look.icons.doc, label: qsTr("Instructions") },
                                    { icon: Look.icons.file, label: qsTr("Files that fit") },
                                    { icon: Look.icons.search, label: qsTr("Parts that match") },
                                    { icon: Look.icons.user, label: qsTr("Your question") }
                                ]
                                delegate: Row {
                                    required property var modelData
                                    required property int index
                                    spacing: 6
                                    // As wide as its longest word needs (no word is broken), two lines at most
                                    TextMetrics { id: stepWord; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); text: modelData.label.split(" ").reduce((a, b) => b.length > a.length ? b : a, "") }
                                    Rectangle {
                                        width: Math.max(72, Math.ceil(stepWord.advanceWidth) + 16); height: 50
                                        radius: Look.square ? 0 : 7
                                        color: Look.mono ? Look.paper : Look.classic ? Look.quote : Look.rgba(Look.primary, Look.dark ? 0.14 : 0.06)
                                        border.width: 1; border.color: Look.mono ? Look.ink : Look.tileBorder
                                        Column {
                                            anchors.centerIn: parent
                                            width: parent.width - 6
                                            spacing: 3
                                            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 13; lineWidth: 1.8; color: Look.mono ? Look.ink : Look.primary; path: modelData.icon }
                                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData.label; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                                        }
                                    }
                                    PathIcon { visible: index < 3; anchors.verticalCenter: parent.verticalCenter; size: 10; lineWidth: 2.2; color: Look.muted; path: Look.icons.right }
                                }
                            }
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            readonly property var longOnes: page.p ? (page.p.files || []).filter((f, i) => page.fits[i] === "parts").map(f => f.name) : []
                            text: longOnes.length === 1 ? qsTr("%1 is too long to read whole, so for each question only its parts that share the question’s words go in.").arg(longOnes[0])
                                : longOnes.length > 1 ? qsTr("%1 files are too long to read whole, so for each question only their parts that share the question’s words go in.").arg(longOnes.length)
                                : qsTr("Every file here fits whole, so the professor reads them all with each question.")
                            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: page.openId === "" ? listFlick : flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }

    component Card: Rectangle {
        default property alias content: inner.data
        height: inner.implicitHeight + 32
        radius: Look.r
        color: Look.mono ? Look.paper : Look.tile
        border.width: 1; border.color: Look.tileBorder
        Column {
            id: inner
            x: 16; y: 16
            width: parent.width - 32
            spacing: 10
        }
    }
}
