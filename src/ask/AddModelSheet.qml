import QtQuick
import Zirah.Ui

// Add a model of your own (0.9.6; the user, 21 Dec 2026: "i should be able to
// include any model my choice, not just limited list"; "File or Hugging Face
// link"): any chat model in a .gguf file, from this computer or from a
// Hugging Face page. Zirah hasn't checked it, so adding asks an
// administrator's password; it runs walled off like the listed ones.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 130
    property var host: null
    property var result: null               // what the page lookup brought
    property bool looking: false
    property string asked: ""                // what the window asked the service for, to close on success
    property bool answered: false            // the service took the file: the next status says if it's still copying
    property bool offAtOpen: false           // the professor's AI was off: adding turns it on (0.9.8)
    // With no model in use, the chat page shows the off card, with how far it has come (no Models menu)
    readonly property bool noModel: (Ai.status.model || "") === ""
    readonly property var dl: Ai.status.download || ({})
    readonly property var hw: Ai.status.hardware || ({})

    function open() {
        visible = true
        result = null
        looking = false
        asked = ""
        answered = false
        offAtOpen = Ai.checked && Ai.present && !Ai.on
        Ai.clearError()
        link.text = ""
        link.input.forceActiveFocus()
    }
    function close() { visible = false }
    // A page with no .gguf files: the .gguf copies of its model (0.9.8), to look one up
    readonly property var copies: result !== null && result.ok === false && result.copies !== undefined ? result.copies : []
    function lookAt(repo) { link.text = repo; look() }
    function downloads(n) { return Number(n).toLocaleString(Qt.locale(), "f", 0) }
    // Why a file can't be taken, in the window's words (the service's are English)
    function whyText(f) {
        const k = f.whyKey === undefined ? "" : f.whyKey
        if (k === "picture") return qsTr("The picture-reading part of another model")
        if (k === "helper") return qsTr("A helper that makes another model quicker, not a model of its own")
        if (k === "parts") return qsTr("Comes in %1 files: Zirah takes models in one file").arg(f.parts)
        if (k === "imatrix") return qsTr("Notes used to make the smaller files, not a model")
        if (k === "nosha") return qsTr("Hugging Face gives no fingerprint to check it by")
        return f.why === undefined ? "" : f.why
    }
    // None of the model's own files fits (0.9.9; the user, on 0.9.8: DeepSeek V4
    // Flash's page offered only its helper): how much they need, plainly
    readonly property var tooBig: result !== null && result.ok === true && result.tooBig !== undefined ? result.tooBig : null
    // How much memory the AI may use (0.9.11): what it is now, and the most this computer can give
    readonly property var mem: Ai.status.memory || ({})
    function gb(n) { return (Math.round(n * 10) / 10).toLocaleString(Qt.locale(), "f", n % 1 === 0 ? 0 : 1) + " GB" }
    function canGiveFor(need) { return need <= (mem.mostGB || 0) + 1e-6 }
    function stepUp(need) { const s = mem.stepGB || 0.5; return Math.ceil((need - 1e-6) / s) * s }
    function tooBigWords(b) {
        const least = Math.round(b.least), most = Math.round(b.most), can = Math.floor(b.can)
        const needs = least === most ? qsTr("The model itself needs about %1 GB of memory; you give the AI about %2 GB.").arg(least).arg(can)
                                     : qsTr("The model itself needs about %1–%2 GB of memory; you give the AI about %3 GB.").arg(least).arg(most).arg(can)
        return needs + " " + (canGiveFor(b.least) ? qsTr("Give it more below, or in Control Panel › Professor.")
                                                   : qsTr("This computer can give the AI at most %1.").arg(gb(mem.mostGB || 0)))
    }
    // Give it more and add (0.9.11): the memory first, then the file once the AI may use enough
    property var giveThen: null
    function giveAndAdd(f) {
        asked = "link"
        Ai.clearError()
        giveThen = { need: f.needGB || 0, path: f.path, repo: result.repo, revision: result.revision }
        Ai.setMemory(stepUp(f.needGB || 0))
    }
    // (the status and the call's end come in either order: whichever is last adds it)
    function giveNext() {
        const g = giveThen
        if (g === null || Ai.busy !== "" || Ai.error !== "") return
        if (((Ai.status.memory || {}).shareGB || 0) + 1e-6 < g.need) return
        giveThen = null
        Ai.addLink(g.repo, g.revision, g.path)
    }
    function demoLook(words) { link.text = words; look() }
    function look() {
        const t = link.text.trim()
        if (t === "") return
        looking = true
        result = null
        Ai.lookUp(t)
    }
    Connections {
        target: Ai
        function onErrorChanged() { if (Ai.error !== "") sheet.giveThen = null }
        function onLookedUp(r) { sheet.looking = false; sheet.result = r }
        // A small file is in before the window next asks how far, so "copying" is never seen:
        // the call's end and the status after it tell
        function onBusyChanged() { sheet.giveNext(); if (Ai.busy === "" && sheet.asked === "file" && sheet.visible && Ai.error === "") sheet.answered = true }
        function onChanged() {
            sheet.giveNext()
            // (opened by --add-model before the first status came; or turned on elsewhere meanwhile)
            if (sheet.visible && sheet.asked === "") sheet.offAtOpen = Ai.checked && Ai.present && !Ai.on
            if (!sheet.answered) return
            sheet.answered = false
            if (sheet.visible && sheet.dl.state !== "copying" && sheet.dl.state !== "failed") {
                sheet.close()
                sheet.host.toast(sheet.offAtOpen ? qsTr("Added. The professor’s AI is on and answers with it.") : qsTr("Added: it’s in the Models menu."))
            }
        }
    }
    // Once the service has it on its way, the Models menu shows how far
    readonly property bool started: asked !== "" && (dl.state === "downloading" || dl.state === "copying" || dl.state === "checking")
    onStartedChanged: if (started && visible) {
        close()
        host.toast(noModel ? (dl.state === "copying" ? qsTr("Copying the model in: this window shows how far.") : qsTr("Downloading the model: this window shows how far."))
                           : (dl.state === "copying" ? qsTr("Copying the model in: the Models menu shows how far.") : qsTr("Downloading the model: the Models menu shows how far.")))
    }
    function fromFile(path) {
        asked = "file"
        answered = false
        Ai.clearError()
        Ai.addFile(path)
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, Look.dark ? 0.45 : 0.25) }
    MouseArea { anchors.fill: parent; onClicked: sheet.close(); onWheel: (w) => w.accepted = true }
    DropArea {
        anchors.fill: parent
        onEntered: (drag) => drag.accept(Qt.CopyAction)
        onDropped: (drop) => {
            const u = drop.hasUrls ? String(drop.urls[0]) : ""
            if (/\.gguf$/i.test(u)) sheet.fromFile(u)
            else sheet.host.toast(qsTr("Models for Zirah are .gguf files."))
        }
    }
    Rectangle {
        id: card
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 620)
        height: Math.min(parent.height - 48, col.implicitHeight + 40)
        radius: Look.popR
        color: Look.pop
        border.width: 1; border.color: Look.popBorder
        focus: true
        Keys.onEscapePressed: sheet.close()
        MouseArea { anchors.fill: parent }
        Flickable {
            id: flick
            anchors.fill: parent
            anchors.margins: 20
            contentHeight: col.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: col
                width: flick.width
                spacing: 14
                Item {
                    width: parent.width
                    height: 30
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Add a model"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
                    IconButton { objectName: "addModelClose"; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; icon: Look.icons.x; iconSize: 14; tip: qsTr("Close"); onClicked: sheet.close() }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: qsTr("Any chat model in a .gguf file. It runs walled off like the others, here on this computer: it can’t go online or see your files. Zirah hasn’t checked it, so adding one asks for an administrator’s password.")
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    lineHeight: 1.1
                }
                // Added while it's off: on with it, in the same password (one question, not two)
                Rectangle {
                    visible: sheet.offAtOpen
                    width: parent.width
                    height: offNote.implicitHeight + 18
                    radius: Look.ir
                    color: Look.mono ? Look.paper : Look.aiSoft
                    border.width: 1; border.color: Look.mono ? Look.ink : Look.aiLine
                    PathIcon { x: 10; y: 10; size: 14; lineWidth: 2; color: Look.mono ? Look.ink : Look.aiInk; path: Look.icons.info }
                    Text {
                        id: offNote
                        x: 32; y: 9
                        width: parent.width - 44
                        wrapMode: Text.Wrap
                        text: qsTr("The professor’s AI is off. Adding a model turns it on, to answer with this one.")
                        color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                // ---- a file on this computer
                Rectangle {
                    width: parent.width
                    height: fileCol.implicitHeight + 28
                    radius: Look.r
                    color: Look.mono ? Look.paper : Look.tile
                    border.width: 1; border.color: Look.tileBorder
                    Column {
                        id: fileCol
                        x: 14; y: 14
                        width: parent.width - 28
                        spacing: 8
                        Row {
                            spacing: 8
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 1.8; color: Look.mono ? Look.ink : Look.primary; path: Look.icons.folder }
                            Text { text: qsTr("A file on this computer"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: qsTr("One you downloaded yourself, e.g. from a model’s page in your browser. You can also drop it here.")
                            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        PushButton {
                            objectName: "addModelFile"
                            icon: Look.icons.plus
                            text: qsTr("Choose a .gguf file…")
                            enabled: Ai.busy === ""
                            onClicked: sheet.host.pickModelFile(sheet.fromFile)
                        }
                    }
                }
                // ---- a Hugging Face page
                Rectangle {
                    width: parent.width
                    height: linkCol.implicitHeight + 28
                    radius: Look.r
                    color: Look.mono ? Look.paper : Look.tile
                    border.width: 1; border.color: Look.tileBorder
                    Column {
                        id: linkCol
                        x: 14; y: 14
                        width: parent.width - 28
                        spacing: 8
                        Row {
                            spacing: 8
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 1.8; color: Look.mono ? Look.ink : Look.primary; path: Look.icons.save }
                            Text { text: qsTr("From Hugging Face"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                        }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: qsTr("Its page’s link, or its name. Zirah downloads the file you pick once, and checks it against the fingerprint Hugging Face gives.")
                            color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        Row {
                            width: parent.width
                            spacing: 8
                            Field {
                                id: link
                                objectName: "addModelLink"
                                width: parent.width - lookButton.width - 8
                                placeholder: qsTr("huggingface.co/Qwen/Qwen3-14B-GGUF")
                                name: qsTr("A Hugging Face link or name")
                                onAccepted: sheet.look()
                            }
                            PushButton {
                                id: lookButton
                                objectName: "addModelLook"
                                text: sheet.looking ? qsTr("Looking…") : qsTr("Look up", "a Hugging Face link")
                                enabled: !sheet.looking && link.text.trim() !== ""
                                onClicked: sheet.look()
                            }
                        }
                        Text {
                            visible: sheet.result !== null && sheet.result.ok === false && sheet.copies.length === 0
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: sheet.result ? (sheet.result.why || "") : ""
                            color: Look.tone("bad").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                        }
                        // The model as its makers trained it: pages with it as .gguf, its makers' own first
                        Column {
                            objectName: "addModelCopies"
                            visible: sheet.copies.length > 0
                            width: parent.width
                            spacing: 0
                            Text {
                                bottomPadding: 6
                                width: parent.width; wrapMode: Text.Wrap
                                text: qsTr("That page has the model in a form Zirah can’t run. These pages have it as .gguf:")
                                color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                            }
                            Repeater {
                                model: sheet.copies
                                delegate: Item {
                                    id: crow
                                    required property var modelData
                                    required property int index
                                    width: parent.width
                                    height: Math.max(44, copyWords.implicitHeight + 12, copyLook.height + 12)   // (as the files below)
                                    Rectangle { width: parent.width; height: 1; color: Look.line }
                                    Column {
                                        id: copyWords
                                        x: 4; anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - copyLook.width - 20
                                        Text {
                                            width: parent.width; elide: Text.ElideMiddle
                                            text: crow.modelData.repo
                                            color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                        }
                                        Text {
                                            width: parent.width; elide: Text.ElideRight
                                            text: crow.modelData.makers === true ? qsTr("From the makers · %1 downloads").arg(sheet.downloads(crow.modelData.downloads))
                                                                                 : qsTr("%1 downloads").arg(sheet.downloads(crow.modelData.downloads))
                                            color: crow.modelData.makers === true ? Look.tone("ok").ink : Look.muted
                                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                        }
                                    }
                                    PushButton {
                                        id: copyLook
                                        objectName: "addModelCopyLook"
                                        anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                                        primary: crow.index === 0
                                        text: qsTr("Look up", "a Hugging Face link")
                                        fontSize: 12.5
                                        enabled: !sheet.looking
                                        onClicked: sheet.lookAt(crow.modelData.repo)
                                    }
                                }
                            }
                        }
                        // The page's files, the one that fits best first
                        Column {
                            visible: sheet.result !== null && sheet.result.ok === true
                            width: parent.width
                            spacing: 0
                            Text {
                                bottomPadding: 6
                                text: !(sheet.result && sheet.result.ok) ? "" : sheet.tooBig ? sheet.result.repo
                                      : qsTr("%1 · choose one: smaller ones are quicker, bigger ones a little cleverer").arg(sheet.result.repo)
                                width: parent.width; wrapMode: Text.Wrap
                                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Text {
                                objectName: "addModelTooBig"
                                visible: sheet.tooBig !== null
                                bottomPadding: 8
                                width: parent.width; wrapMode: Text.Wrap
                                text: sheet.tooBig !== null ? sheet.tooBigWords(sheet.tooBig) : ""
                                color: Look.tone("bad").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                            }
                            Repeater {
                                model: sheet.result && sheet.result.ok ? sheet.result.files : []
                                delegate: Item {
                                    id: frow
                                    required property var modelData
                                    readonly property bool usable: modelData.fits && !modelData.why
                                    readonly property bool picked: sheet.result.pick !== "" && modelData.path === sheet.result.pick
                                    width: parent.width
                                    // (as tall as its words: at Larger text, or in Urdu, a why on
                                    // two lines ran into the next file in 46 px)
                                    // Too big for what the AI may use, not for this computer (0.9.11)
                                    readonly property bool giveMore: !modelData.fits && !modelData.why && sheet.canGiveFor(modelData.needGB || 0)
                                    height: Math.max(46, fileWords.implicitHeight + 12, getButton.visible ? getButton.height + 12 : 0, giveButton.visible ? giveButton.height + 12 : 0)
                                    Rectangle { width: parent.width; height: 1; color: Look.line }
                                    Rectangle { visible: frow.picked; anchors.fill: parent; anchors.topMargin: 1; color: Look.rgba(Look.primary, Look.dark ? 0.16 : 0.06) }
                                    Column {
                                        id: fileWords
                                        x: 4; anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - (getButton.visible ? getButton.width + 20 : giveButton.visible ? giveButton.width + 20 : 8)
                                        Text {
                                            width: parent.width; elide: Text.ElideMiddle
                                            text: frow.modelData.path.replace(/^.*\//, "")
                                            color: frow.usable ? Look.ink : Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                        }
                                        Text {
                                            width: parent.width; wrapMode: Text.Wrap
                                            text: frow.modelData.why ? qsTr("%1 · %2").arg(Ai.bytes(frow.modelData.bytes)).arg(sheet.whyText(frow.modelData))
                                                : !frow.modelData.fits ? (frow.giveMore ? qsTr("%1 · needs about %2; you give the AI %3").arg(Ai.bytes(frow.modelData.bytes)).arg(sheet.gb(frow.modelData.needGB || 0)).arg(sheet.gb(sheet.mem.shareGB || 0))
                                                                                        : qsTr("%1 · needs about %2; this computer can give the AI at most %3").arg(Ai.bytes(frow.modelData.bytes)).arg(sheet.gb(frow.modelData.needGB || 0)).arg(sheet.gb(sheet.mem.mostGB || 0)))
                                                : qsTr("%1 · fits this computer").arg(Ai.bytes(frow.modelData.bytes))
                                            color: frow.usable ? Look.muted : (frow.modelData.why ? Look.muted : Look.tone("bad").ink)
                                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                                        }
                                    }
                                    PushButton {
                                        id: getButton
                                        objectName: "addModelGet"
                                        anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                                        visible: frow.usable
                                        primary: frow.picked
                                        text: qsTr("Get · %1").arg(Ai.bytes(frow.modelData.bytes))
                                        fontSize: 12.5
                                        enabled: Ai.busy === ""
                                        onClicked: { sheet.asked = "link"; Ai.clearError(); Ai.addLink(sheet.result.repo, sheet.result.revision, frow.modelData.path) }
                                    }
                                    PushButton {
                                        id: giveButton
                                        objectName: "addModelGiveMore"
                                        anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                                        visible: frow.giveMore
                                        text: qsTr("Give it %1 and add").arg(sheet.gb(sheet.stepUp(frow.modelData.needGB || 0)))
                                        fontSize: 12.5
                                        enabled: Ai.busy === "" && sheet.giveThen === null
                                        onClicked: sheet.giveAndAdd(frow.modelData)
                                    }
                                }
                            }
                        }
                    }
                }
                // What went wrong when adding (a wrong file, no password)
                Rectangle {
                    visible: sheet.asked !== "" && (Ai.error !== "" || sheet.dl.state === "failed")
                    width: parent.width
                    height: errText.implicitHeight + 20
                    radius: Look.ir
                    color: Look.tone("bad").soft
                    border.width: Look.mono ? 1 : 0; border.color: Look.ink
                    PathIcon { x: 10; y: 11; size: 14; lineWidth: 2; color: Look.tone("bad").ink; path: Look.icons.warn }
                    Text {
                        id: errText
                        x: 32; y: 10
                        width: parent.width - 44
                        wrapMode: Text.Wrap
                        text: Ai.error !== "" ? Ai.error : (sheet.dl.error || "")
                        color: Look.tone("bad").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: qsTr("Chat models only: usually one with “Instruct” or “Chat” in its name. Models that come in several files, add-ons (LoRA) and picture-reading parts can’t be used.")
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
        ScrollBar { flickable: flick; anchors.right: parent.right; anchors.rightMargin: 4; anchors.top: flick.top; anchors.bottom: flick.bottom }
    }
}
