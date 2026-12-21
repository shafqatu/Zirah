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
    // What a model needs, in words: models.json says "16 GB, or an 8 GB graphics card"
    function memWords(m) {
        const r = /^(\d+(?:\.\d+)?) GB, or an? (\d+(?:\.\d+)?) GB graphics card$/.exec(m.memText || "")
        return r ? qsTr("%1 GB, or a graphics card with %2 GB").arg(r[1]).arg(r[2]) : (m.memText || (m.needGB + " GB"))
    }
    function machineWords() {
        const mem = hw.memGB ? qsTr("this one has %1 GB").arg(Math.round(hw.memGB)) : ""
        const gpu = hw.gpu && hw.gpu.usable ? qsTr("a graphics card it can use") : qsTr("no graphics card")
        return mem !== "" ? mem + ", " + gpu : gpu
    }
    function minutesLeft(d) {
        if (!d.rate || d.rate <= 0 || !d.total) return ""
        const s = Math.max(1, Math.round((d.total - d.done) / d.rate))
        return s < 60 ? qsTr("%1 s").arg(s) : qsTr("%1 min").arg(Math.ceil(s / 60))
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
        Repeater {
            model: menu.listed.concat(menu.own)
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property var m: modelData
                readonly property bool inUse: m.inUse === true
                readonly property bool getting: menu.dl.id === m.id && (menu.dl.state === "downloading" || menu.dl.state === "checking" || menu.dl.state === "copying")
                readonly property bool tooBig: m.fits === false && !m.installed
                width: parent.width
                height: rowCol.implicitHeight + 16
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
                        Text { text: row.m.name; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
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
                        text: row.tooBig ? qsTr("Needs %1; this computer has %2 GB").arg(menu.memWords(row.m)).arg(Math.round(menu.hw.memGB || 0))
                              : row.m.own ? qsTr("Not checked by Zirah · from %1").arg(String(row.m.from || "").replace(/^https:\/\/huggingface\.co\//, ""))
                              : row.m.recommended && !row.inUse ? qsTr("The best fit for this computer") : String(row.m.what || "").replace(/\.$/, "")
                        color: row.tooBig ? Look.tone("bad").ink : Look.muted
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
                    Repeater {
                        model: [{ w: qsTr("quick"), n: row.m.speed || 0 }, { w: qsTr("clever"), n: row.m.smart || 0 }]
                        delegate: Row {
                            id: pair
                            required property var modelData
                            spacing: 6
                            Text { width: 40; text: pair.modelData.w; color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                            Row {
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                Accessible.role: Accessible.StaticText
                                Accessible.name: qsTr("%1 of 5").arg(pair.modelData.n)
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
                        visible: row.m.installed && !row.inUse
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
                    Column {
                        visible: row.getting
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        spacing: 4
                        Item {
                            width: parent.width; height: 14
                            Text { text: menu.dl.state === "checking" ? qsTr("Checking…") : (menu.dl.state === "copying" ? qsTr("Copying %1 of %2") : qsTr("%1 of %2")).arg(Ai.bytes(menu.dl.done || 0)).arg(Ai.bytes(menu.dl.total || row.m.bytes || 0)); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                            Text { anchors.right: parent.right; text: menu.minutesLeft(menu.dl); color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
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
