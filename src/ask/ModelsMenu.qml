import QtQuick
import Zirah.Ui

// Choosing the model, in the window (board AIWindow "Models"): every model
// Zirah offers, how quick and how clever, the one in use, Use it for one on
// the computer, Get for one that fits (downloaded in place, with how far it
// is), and why one is too big. It's one model for the whole computer: the
// professor's card and Zirah Office use the same one. Below Zirah's list, the
// person's own models (0.9.6: "any model my choice"), and Add a model….
Pop {
    id: menu
    cardWidth: 470
    readonly property var st: Ai.status
    readonly property var hw: st.hardware || ({})
    readonly property var dl: st.download || ({})
    signal openPanel()
    signal addModel()
    readonly property var listed: (st.models || []).filter(m => !m.own)
    readonly property var own: (st.models || []).filter(m => m.own === true)

    // Every row's buttons as wide as the widest, so the quick and clever bars line up
    property real widestAction: 112
    // How much memory the AI may use (0.9.11, Control Panel › Professor's slider)
    readonly property var mem: st.memory || ({})
    function gb(n) { return (Math.round(n * 10) / 10).toLocaleString(Qt.locale(), "f", n % 1 === 0 ? 0 : 1) + " GB" }
    // A model that needs more than that: what it needs, and whether giving more would do
    function needWords(m) {
        const need = m.needGB || 0
        if (need <= (mem.mostGB || 0) + 1e-6) return qsTr("Needs %1; you give the AI %2").arg(gb(need)).arg(gb(mem.shareGB || 0))
        return qsTr("Needs %1; this computer can give the AI at most %2").arg(gb(need)).arg(gb(mem.mostGB || 0))
    }
    function machineWords() {
        const mem = hw.memGB ? qsTr("this one has %1 GB").arg(Math.round(hw.memGB)) : ""
        const gpu = hw.gpu && hw.gpu.usable ? qsTr("a graphics card it can use") : qsTr("no graphics card")
        return mem !== "" ? mem + ", " + gpu : gpu
    }
    function minutesLeft(d) {
        if (!d.rate || d.rate <= 0 || !d.total || d.done >= d.total || d.state === "checking") return ""
        const s = Math.max(1, Math.round((d.total - d.done) / d.rate))
        return s < 60 ? qsTr("%1 s").arg(s) : qsTr("%1 min").arg(Math.ceil(s / 60))
    }
    // An own model that didn't come and is gone from the list (0.9.9; the
    // user, on 0.9.8: a helper downloaded for 11 minutes, refused and dropped,
    // with the sheet that would have said why long closed): why, here, till
    // OK or the next download, the AI service's restarts too
    readonly property bool notAdded: dl.state === "failed" && dl.dropped === true
    function whyWords(d) {
        return d.whyKey === "helper" ? qsTr("This is a helper that makes another model quicker, not a model of its own. Add the model it belongs to.") : (d.error || "")
    }
    function notAddedWords(d) {
        const t = qsTr("Couldn’t add %1: %2").arg(d.name || d.id || "").arg(menu.whyWords(d))
        return d.deleted ? t + " " + qsTr("The file was deleted.") : t
    }

    Column {
        width: parent.width
        spacing: 4
        Item {
            width: parent.width
            height: Math.max(modelHead.height, modelSub.height) + 6
            Text { id: modelHead; x: 4; text: qsTr("Model"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
            Text {
                id: modelSub
                anchors.left: modelHead.right; anchors.leftMargin: 8; anchors.right: parent.right; anchors.rightMargin: 4
                y: modelHead.baselineOffset - baselineOffset
                wrapMode: Text.Wrap
                text: qsTr("one for the whole computer · %1").arg(menu.machineWords())
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        // Why the model you added isn't here
        Rectangle {
            objectName: "notAddedNote"
            visible: menu.notAdded
            width: parent.width
            height: Math.max(noteText.implicitHeight, noteOk.height) + 20
            radius: Look.ir
            color: Look.tone("bad").soft
            border.width: Look.mono ? 1 : 0; border.color: Look.ink
            PathIcon { x: 10; y: 11; size: 14; lineWidth: 2; color: Look.tone("bad").ink; path: Look.icons.warn }
            Text {
                id: noteText
                x: 32; y: 10
                width: parent.width - x - noteOk.width - 22
                wrapMode: Text.Wrap
                text: menu.notAdded ? menu.notAddedWords(menu.dl) : ""
                color: Look.tone("bad").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
            PushButton {
                id: noteOk
                objectName: "notAddedOk"
                anchors.right: parent.right; anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("OK")
                fontSize: 12.5
                enabled: Ai.busy === ""
                onClicked: Ai.cancelDownload()
            }
        }
        Repeater {
            model: menu.listed.concat(menu.own)
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property var m: modelData
                readonly property bool inUse: m.inUse === true
                readonly property bool getting: menu.dl.id === m.id && (menu.dl.state === "downloading" || menu.dl.state === "checking" || menu.dl.state === "copying")
                // (one here too, once the person gives the AI less than it needs, 0.9.11)
                readonly property bool tooBig: m.fits === false
                readonly property bool canGiveMore: tooBig && (m.needGB || 0) <= (menu.mem.mostGB || 0) + 1e-6
                // Its download stopped: why, in place of the third line (Get tries again)
                readonly property bool failed: menu.dl.id === m.id && menu.dl.state === "failed" && !m.installed && (menu.dl.error || "") !== ""
                width: parent.width
                height: Math.max(rowCol.implicitHeight, row.getting ? howFar.implicitHeight : 0) + 16
                radius: Look.square ? 0 : 8
                color: inUse ? (Look.mono ? Look.paper : Look.rgba(Look.primary, Look.dark ? 0.2 : 0.08)) : "transparent"
                border.width: inUse && Look.mono ? 1.5 : 0; border.color: Look.ink
                opacity: tooBig ? 0.6 : 1
                Column {
                    id: rowCol
                    x: 10; y: 8
                    width: (bars.visible ? bars.x : removeOwn.visible ? removeOwn.x : actions.x) - 22
                    spacing: 1
                    Row {
                        spacing: 6
                        // (no wider than its column: a long name of an own model wraps)
                        Text {
                            width: Math.min(implicitWidth, rowCol.width - (row.inUse ? 19 : 0))
                            wrapMode: Text.Wrap
                            text: row.m.name; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                        PathIcon { visible: row.inUse; anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.4; color: Look.ink; path: Look.icons.check }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: (row.m.own ? [qsTr("Added by you"), row.m.tier || "", row.m.bytes ? Ai.bytes(row.m.bytes) : ""]
                                         : [row.m.by || "", row.m.tier || "", row.m.bytes ? Ai.bytes(row.m.bytes) : ""]).filter(x => x !== "").join(" · ")
                        color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: row.failed ? menu.dl.error
                              : row.tooBig ? menu.needWords(row.m)
                              : row.m.own ? qsTr("Not checked by Zirah · from %1").arg(String(row.m.from || "").replace(/^https:\/\/huggingface\.co\//, ""))
                              : row.m.recommended && !row.inUse ? qsTr("The best fit for this computer") : String(row.m.what || "").replace(/\.$/, "")
                        color: row.tooBig || row.failed ? Look.tone("bad").ink : Look.muted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                // Quick and clever, out of five (not known for an own model)
                Column {
                    id: bars
                    visible: !row.m.own
                    anchors.right: actions.left; anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5
                    // The two words as wide as the wider of them (0.9.9: "schnell" ran
                    // into its bars at Larger text, in 40 px)
                    TextMetrics { id: quickWord; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); text: qsTr("quick") }
                    TextMetrics { id: cleverWord; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); text: qsTr("clever") }
                    Repeater {
                        model: [{ w: qsTr("quick"), n: row.m.speed || 0 }, { w: qsTr("clever"), n: row.m.smart || 0 }]
                        delegate: Row {
                            id: pair
                            required property var modelData
                            spacing: 6
                            Text { width: Math.max(40, Math.ceil(Math.max(quickWord.advanceWidth, cleverWord.advanceWidth))); text: pair.modelData.w; color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                            Row {
                                id: barRow
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                Accessible.role: Accessible.StaticText
                                Accessible.name: qsTr("%1 of 5").arg(pair.modelData.n)
                                HoverHandler { id: barHover }
                                HoverTip { target: barRow; hovered: barHover.hovered; text: qsTr("%1 of 5").arg(pair.modelData.n) }
                                Repeater {
                                    model: 5
                                    delegate: Rectangle {
                                        required property int index
                                        width: 9; height: 4; radius: Look.square ? 0 : 2
                                        color: index < pair.modelData.n ? (Look.mono ? Look.ink : Look.primary) : (Look.mono ? Look.paper : Look.track)
                                        border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                    }
                                }
                            }
                        }
                    }
                }
                // An own model can go from here (an administrator's password, as any model)
                IconButton {
                    id: removeOwn
                    objectName: "removeOwnModel"
                    visible: row.m.own === true && !row.inUse && !row.getting
                    anchors.right: actions.left; anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    icon: Look.icons.trash; iconSize: 14; color: Look.muted
                    tip: qsTr("Remove %1").arg(row.m.name)
                    onClicked: Ai.remove(row.m.id)
                }
                // What can be done with it
                Item {
                    id: actions
                    anchors.right: parent.right; anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: menu.widestAction; height: 32
                    Text {
                        visible: row.inUse
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("In use"); color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }

                    PushButton {
                        id: useButton
                        objectName: "useModel"
                        onImplicitWidthChanged: menu.widestAction = Math.max(menu.widestAction, implicitWidth)
                        visible: row.m.installed && !row.inUse && !row.tooBig
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Use it")
                        onClicked: { Ai.use(row.m.id); menu.close() }
                    }
                    PushButton {
                        id: getButton
                        objectName: "getModel"
                        onImplicitWidthChanged: menu.widestAction = Math.max(menu.widestAction, implicitWidth)
                        visible: !row.m.installed && !row.getting && !row.tooBig
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        icon: Look.icons.save
                        text: qsTr("Get · %1").arg(Ai.bytes(row.m.bytes || 0))
                        enabled: !(menu.dl.state === "downloading" || menu.dl.state === "checking")
                        onClicked: Ai.download(row.m.id)
                    }
                    // Too big for what the AI may use, but not for this computer:
                    // the slider in Control Panel › Professor (0.9.11)
                    PushButton {
                        id: giveButton
                        objectName: "giveMoreMemory"
                        onImplicitWidthChanged: menu.widestAction = Math.max(menu.widestAction, implicitWidth)
                        visible: row.canGiveMore && !row.inUse && !row.getting
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Give more…")
                        onClicked: { Ask.openPage("ai"); menu.close() }
                    }
                    Column {
                        id: howFar
                        visible: row.getting
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        spacing: 4
                        // How much is here, and the time left: side by side when both
                        // fit, else the time under it (0.9.9: in one 14-px row without
                        // widths they ran into each other, "952 MB of 3.8 GB2 min")
                        Item {
                            id: dlWords
                            width: parent.width
                            readonly property bool oneLine: dlGot.implicitWidth + 6 + dlLeft.implicitWidth <= width
                            height: oneLine ? Math.max(dlGot.height, dlLeft.height) : dlGot.height + (dlLeft.text !== "" ? dlLeft.height : 0)
                            Text {
                                id: dlGot
                                width: Math.min(implicitWidth, parent.width)
                                wrapMode: Text.Wrap
                                maximumLineCount: 2; elide: Text.ElideRight
                                text: menu.dl.state === "checking" ? qsTr("Checking…") : (menu.dl.state === "copying" ? qsTr("Copying %1 of %2") : qsTr("%1 of %2")).arg(Ai.bytes(menu.dl.done || 0)).arg(Ai.bytes(menu.dl.total || row.m.bytes || 0))
                                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                            }
                            Text {
                                id: dlLeft
                                anchors.right: parent.right
                                y: dlWords.oneLine ? 0 : dlGot.height
                                width: Math.min(implicitWidth, parent.width)
                                elide: Text.ElideRight
                                text: menu.minutesLeft(menu.dl)
                                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                            }
                        }
                        Rectangle {
                            width: parent.width; height: 4; radius: Look.square ? 0 : 2
                            color: Look.track
                            border.width: Look.mono ? 1 : 0; border.color: Look.ink
                            Rectangle { width: parent.width * Math.min(1, (menu.dl.done || 0) / Math.max(1, menu.dl.total || 1)); height: parent.height; radius: parent.radius; color: Look.mono ? Look.ink : Look.primary }
                        }
                    }
                }
            }
        }
        // Any other model
        Item {
            width: parent.width
            height: Math.max(40, addHint.implicitHeight + 10)
            PushButton {
                id: addButton
                objectName: "addModel"
                x: 4; anchors.verticalCenter: parent.verticalCenter
                icon: Look.icons.plus
                text: qsTr("Add a model…")
                fontSize: 12.5
                onClicked: { menu.close(); menu.addModel() }
            }
            Text {
                id: addHint
                anchors.left: addButton.right; anchors.leftMargin: 14
                anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignRight
                wrapMode: Text.Wrap
                text: qsTr("any chat model in a .gguf file, from this computer or Hugging Face")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        Rectangle { width: parent.width; height: 1; color: Look.line }
        Item {
            width: parent.width
            height: Math.max(footText.implicitHeight, 20) + 12
            Text {
                id: footText
                x: 4; y: 8
                width: parent.width - panelLink.implicitWidth - 20
                wrapMode: Text.Wrap
                text: qsTr("Switching takes about 20 seconds while it loads. The professor’s card and Zirah Office use the same one.")
                color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
            TextLink {
                id: panelLink
                objectName: "modelsInControlPanel"
                anchors.right: parent.right; anchors.rightMargin: 4
                anchors.verticalCenter: footText.verticalCenter
                text: qsTr("Control Panel › Professor")
                onClicked: { Ask.openPage("ai"); menu.close() }
            }
        }
    }
}
