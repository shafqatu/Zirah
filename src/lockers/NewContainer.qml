import QtQuick
import Zirah.Ui
import Zirah.Lockers

// Making a container: the image and a name, the ports it answers on (this
// computer only, or also the network), the folders it may use, its settings
// (a secret is kept as a Podman secret, not in its settings), and when it
// runs. On the right, a picture of what it can reach that follows every
// choice, and the same thing as a command.
Item {
    id: page
    property string image: ""
    property string name: ""
    property var ports: []          // [{ host, inside, proto }]
    property string reach: "local"
    property var folders: []        // [{ host, inside, readOnly }]
    property var env: []            // [{ key, value, secret }]
    property bool atLogin: false
    property bool restart: true
    property int memoryMB: 0
    property bool nameTouched: false
    readonly property var spec: ({ image: image.trim(), name: name.trim(), ports: ports, reach: reach, folders: folders, env: env,
                                   atLogin: atLogin, restart: restart, memoryMB: memoryMB })
    readonly property string problem: Lockers.problemWith(spec)
    readonly property var hero: Look.heroOf("#4F46E5")
    readonly property var deep: Look.deepOf("#4F46E5")
    property bool busy: false

    function setList(which, i, key, value) {
        const list = page[which].slice()
        list[i] = Object.assign({}, list[i], { [key]: value })
        page[which] = list
    }
    // (Rows are made again after a removal, so each shows its own values)
    function removeFrom(which, i) { const list = page[which].slice(); list.splice(i, 1); page[which] = []; page[which] = list }
    function freePort(p) {
        const used = new Set(page.ports.map(x => x.host))
        for (let i = 0; i < Lockers.items.count; ++i) for (const q of Lockers.items.get(i).ports) used.add(q.host)
        let h = p < 1024 ? 8000 + p : p
        while (used.has(h)) ++h
        return h
    }
    // The image's own suggestions: its ports, its folders, its settings
    function useDefaults() {
        if (!nameTouched) name = image.trim() === "" ? "" : Lockers.suggestName(image.trim())
        if (image.trim() !== "") Lockers.imageDefaults(image.trim())
    }
    Component.onCompleted: useDefaults()
    Timer { id: settle; interval: 500; onTriggered: page.useDefaults() }
    Connections {
        target: Lockers
        function onDefaults(ref, facts) {
            if (ref !== page.image.trim() || !facts.here) return
            if (page.ports.length === 0) page.ports = (facts.ports || []).map(p => ({ host: page.freePort(p.inside), inside: p.inside, proto: p.proto || "tcp" }))
        }
        function onCreated(n) { page.busy = false }
        function onDone(what, ok) { if (what === "create") page.busy = false }
    }

    PageHeader {
        id: head
        x: 18; y: 14
        width: parent.width - 36
        title: qsTr("New container")
        sub: page.image.trim() === "" ? qsTr("Pick an image, then what it may reach. Everything can be changed later.")
                                      : qsTr("From %1. Everything here can be changed later.").arg(page.image.trim().replace(/^docker\.io\/(library\/)?/, ""))
    }

    // ---- the form ----
    Flickable {
        id: form
        anchors.top: head.bottom; anchors.topMargin: 12
        anchors.left: parent.left; anchors.leftMargin: 18
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        width: Math.min(450, (parent.width - 50) * 0.58)
        contentHeight: formCol.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: formCol
            width: form.width - 12
            spacing: 9

            Section {
                title: qsTr("Image and name"); icon: "layers"
                Row {
                    spacing: 8
                    Field {
                        id: imageField
                        width: Math.min(270, parent.parent.width - pickImage.width - 8)   // (the button stays inside the card)
                        mono: true
                        text: page.image
                        placeholder: "docker.io/library/nginx:alpine"
                        onEdited: { page.image = text; settle.restart() }
                    }
                    PushButton {
                        id: pickImage
                        text: qsTr("Images here…"); fontSize: 12
                        onClicked: {
                            const list = []
                            for (let i = 0; i < Lockers.images.count; ++i) {
                                const im = Lockers.images.get(i)
                                if (im.pulling < -1 && im.repo !== "<none>" && im.box === "") list.push({ id: im.registry + "/" + im.repo + ":" + im.tag, label: im.name })
                            }
                            if (list.length === 0) list.push({ id: "", label: qsTr("No images yet: get one in Images"), enabled: false })
                            win.popMenu(pickImage, list, (id) => { page.image = id; imageField.text = id; page.ports = []; page.env = []; page.useDefaults() })
                        }
                    }
                }
                Row {
                    spacing: 8
                    Text { width: 42; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Name"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    Field { width: 160; text: page.name; onEdited: { page.name = text; page.nameTouched = true } }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Its name in the list."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }

            Section {
                title: qsTr("Reach it at"); icon: "plug"
                more: qsTr("+ Add a port")
                onMoreClicked: page.ports = page.ports.concat([{ host: page.freePort(8080), inside: 80, proto: "tcp" }])
                Repeater {
                    model: page.ports.length
                    delegate: Row {
                        required property int index
                        spacing: 7
                        Field { width: 66; mono: true; Component.onCompleted: text = String(page.ports[index].host); onEdited: page.setList("ports", index, "host", parseInt(text) || 0) }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("on this computer  →"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        Field { width: 66; mono: true; Component.onCompleted: text = String(page.ports[index].inside); onEdited: page.setList("ports", index, "inside", parseInt(text) || 0) }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("inside"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        IconButton { anchors.verticalCenter: parent.verticalCenter; icon: "x"; label: qsTr("Remove this port"); onClicked: page.removeFrom("ports", index) }
                    }
                }
                Text { visible: page.ports.length === 0; width: parent.width; wrapMode: Text.Wrap; text: qsTr("No ports: nothing outside the container can reach it."); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                Segmented {
                    visible: page.ports.length > 0
                    options: [{ label: qsTr("Only this computer"), value: "local" }, { label: qsTr("Also other computers"), value: "network" }]
                    current: page.reach
                    onPicked: (v) => page.reach = v
                }
                Text {
                    visible: page.ports.length > 0 && page.reach === "network"
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Zirah’s firewall still keeps other computers out until you allow it: Security asks the first time one tries, and only on networks you trust.")
                    color: Look.tone("warn").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }

            Section {
                title: qsTr("Folders it can use"); icon: "folder"
                more: qsTr("+ Share a folder")
                onMoreClicked: (anchor) => {
                    const entries = Lockers.homeFolders().filter(f => f !== "Linux files").map(f => ({ id: f, label: f }))
                    win.popMenu(anchor, entries, (f) => page.folders = page.folders.concat([{ host: Lockers.homePath() + "/" + f, inside: "/data", readOnly: false }]))
                }
                Repeater {
                    model: page.folders.length
                    delegate: Column {
                        required property int index
                        readonly property var modelData: page.folders[index] || ({})
                        spacing: 5
                        Row {
                            spacing: 7
                            Field { width: 170; Component.onCompleted: text = page.folders[index].host.replace(Lockers.homePath() + "/", "~/"); onEdited: page.setList("folders", index, "host", text.replace(/^~\//, Lockers.homePath() + "/")) }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: "→"; color: Theme.c.muted; font.pixelSize: Theme.fs(13) }
                            Field { width: 170; mono: true; Component.onCompleted: text = page.folders[index].inside; onEdited: page.setList("folders", index, "inside", text) }
                            IconButton { anchors.verticalCenter: parent.verticalCenter; icon: "x"; label: qsTr("Stop sharing this folder"); onClicked: page.removeFrom("folders", index) }
                        }
                        Row {
                            spacing: 7
                            Toggle { checked: modelData.readOnly; onToggled: (on) => page.setList("folders", index, "readOnly", on) }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Read-only"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Nothing else of your home is visible to it.")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }

            Section {
                title: qsTr("Settings for the app"); icon: "sliders"
                more: qsTr("+ Add")
                onMoreClicked: page.env = page.env.concat([{ key: "", value: "", secret: false }])
                Repeater {
                    model: page.env.length
                    delegate: Row {
                        required property int index
                        readonly property var modelData: page.env[index] || ({})
                        spacing: 7
                        Field { width: 150; mono: true; Component.onCompleted: text = page.env[index].key; placeholder: "NAME"; onEdited: page.setList("env", index, "key", text) }
                        Field {
                            width: 150; mono: true; Component.onCompleted: text = page.env[index].value
                            input.echoMode: modelData.secret ? TextInput.Password : TextInput.Normal
                            onEdited: page.setList("env", index, "value", text)
                        }
                        Toggle { anchors.verticalCenter: parent.verticalCenter; checked: modelData.secret; onToggled: (on) => page.setList("env", index, "secret", on) }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Secret"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        IconButton { anchors.verticalCenter: parent.verticalCenter; icon: "x"; label: qsTr("Remove this setting"); onClicked: page.removeFrom("env", index) }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("A secret is kept as a Podman secret on your encrypted disk and handed to the app at start; it isn’t written into the container’s settings.")
                    color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }

            Section {
                title: qsTr("When it runs"); icon: "clock"
                // (the second switch goes under the first where they don't fit side by side)
                Flow {
                    width: parent.width
                    spacing: 17
                    Row {
                        spacing: 7
                        Toggle { checked: page.atLogin; onToggled: (on) => page.atLogin = on }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Start when I log in"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    Row {
                        spacing: 7
                        Toggle { checked: page.restart; onToggled: (on) => page.restart = on }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Restart if it stops"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
                Row {
                    spacing: 7
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Memory, at most"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    Segmented {
                        options: [{ label: qsTr("No limit"), value: 0 }, { label: "512 MB", value: 512 }, { label: "1 GB", value: 1024 }, { label: "4 GB", value: 4096 }]
                        current: page.memoryMB
                        onPicked: (v) => page.memoryMB = v
                    }
                }
            }
        }
    }
    ScrollBar { flickable: form; anchors.left: form.right; anchors.top: form.top; anchors.bottom: form.bottom; width: 10 }

    // ---- what it can reach, as a picture ----
    Item {
        id: right
        anchors.top: head.bottom; anchors.topMargin: 12
        anchors.left: form.right; anchors.leftMargin: 14
        anchors.right: parent.right; anchors.rightMargin: 18
        anchors.bottom: parent.bottom; anchors.bottomMargin: 16

        Rectangle {
            id: pic
            width: parent.width
            anchors.top: parent.top
            anchors.bottom: cmd.top; anchors.bottomMargin: 10
            radius: Look.heroR
            border.width: 1; border.color: page.hero.border
            gradient: Gradient {
                GradientStop { position: 0; color: page.hero.a }
                GradientStop { position: 1; color: page.hero.b }
            }
            clip: true
            Text {
                x: 16; y: 13
                text: qsTr("WHAT %1 CAN REACH").arg((page.name.trim() || qsTr("IT")).toUpperCase())
                color: page.hero.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
            }
            readonly property real cx: width / 2
            readonly property real cy: 36 + (height - 36) / 2
            readonly property var spokes: [
                { title: page.ports.length === 0 ? qsTr("No ports") : (page.ports.length === 1 ? qsTr("Port %1").arg(page.ports[0].host) : qsTr("%1 ports").arg(page.ports.length)), icon: "plug",
                  text: page.ports.length === 0 ? qsTr("Nothing outside can reach it.") : (page.reach === "local" ? qsTr("From this computer only.") : qsTr("Other computers too, once the firewall allows them.")),
                  tone: page.reach === "network" && page.ports.length ? "warn" : "info" },
                { title: page.folders.length === 0 ? qsTr("None of your files") : qsTr("%n folder(s)", "", page.folders.length), icon: "folder",
                  text: page.folders.length === 0 ? qsTr("It sees only what’s inside it.") : page.folders.map(f => f.host.split("/").pop() + (f.readOnly ? qsTr(" (read)") : "")).join(", "),
                  tone: "info" },
                { title: qsTr("Online as “%1”").arg(page.name.trim() || "…"), icon: "globe", text: qsTr("Through the app firewall: allowed on Standard, asks first on Strict."), tone: "info" },
                { title: page.env.filter(e => e.secret).length ? qsTr("%n secret(s)", "", page.env.filter(e => e.secret).length) : qsTr("No admin rights"), icon: page.env.filter(e => e.secret).length ? "key" : "shield",
                  text: page.env.filter(e => e.secret).length ? qsTr("Handed over at start, not kept in its settings.") : qsTr("Root inside it is you outside."), tone: "info" }
            ]
            Canvas {
                anchors.fill: parent
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    ctx.strokeStyle = page.hero.mid
                    ctx.lineWidth = 2
                    ctx.setLineDash(Look.mono ? [4, 3] : [5, 4])
                    // From the container to each card's nearest corner
                    for (let i = 0; i < spokeRep.count; ++i) {
                        const s = spokeRep.itemAt(i)
                        if (!s) continue
                        const x = i % 2 === 0 ? s.x + s.width : s.x, y = i < 2 ? s.y + s.height : s.y
                        ctx.beginPath(); ctx.moveTo(pic.cx, pic.cy); ctx.lineTo(x, y); ctx.stroke()
                    }
                }
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                Connections { target: page; function onSpecChanged() { lines.requestPaint() } }
                id: lines
            }
            Rectangle {
                x: pic.cx - 60; y: pic.cy - 40
                width: 120; height: 80
                radius: Look.ir
                border.width: Look.mono || Look.classic ? 1 : 0; border.color: page.deep.border
                gradient: Gradient { GradientStop { position: 0; color: page.deep.a } GradientStop { position: 1; color: page.deep.b } }
                Column {
                    anchors.centerIn: parent
                    spacing: 3
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: page.name.trim() || qsTr("new"); width: 108; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; color: page.deep.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; width: 108; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideMiddle; text: page.image.trim().replace(/^docker\.io\/(library\/)?/, "") || "…"; color: page.deep.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
            Repeater {
                id: spokeRep
                model: pic.spokes
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: Math.min(172, pic.width / 2 - 14)
                    onHeightChanged: lines.requestPaint()
                    height: spokeCol.implicitHeight + 16
                    x: index % 2 === 0 ? 10 : pic.width - width - 10
                    y: index < 2 ? 40 : pic.height - height - 12
                    radius: Look.ir
                    color: Look.cardSolid
                    border.width: 1; border.color: Look.cardBorder
                    Column {
                        id: spokeCol
                        x: 9; y: 8; width: parent.width - 18
                        spacing: 3
                        Row {
                            spacing: 6
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[modelData.icon]; size: 14; lineWidth: 2.2; color: Look.tone(modelData.tone).ink }
                            Text { width: parent.parent.width - 22; elide: Text.ElideRight; text: modelData.title; color: Look.tone(modelData.tone).ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); lineHeight: 1.1 }
                    }
                }
            }
        }

        Rectangle {
            id: cmd
            anchors.bottom: buttons.top; anchors.bottomMargin: 10
            width: parent.width
            height: cmdCol.implicitHeight + 16
            radius: Look.ir
            color: Look.code
            border.width: 1; border.color: Look.cardBorder
            clip: true
            Column {
                id: cmdCol
                x: 11; y: 8; width: parent.width - 22
                spacing: 4
                Text { text: page.atLogin ? qsTr("The same as a command (Lockers writes a Quadlet file instead, so it starts at login)") : qsTr("The same, as a command (for reference)")
                       width: parent.width; elide: Text.ElideRight; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                TextEdit {
                    width: parent.width
                    readOnly: true; selectByMouse: true
                    text: page.spec.name !== "" && page.spec.image !== "" ? Lockers.commandFor(page.spec) : "podman run -d --name … IMAGE"
                    color: Theme.c.text; font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(10)
                    wrapMode: TextEdit.WrapAnywhere
                }
            }
        }
        Row {
            id: buttons
            anchors.bottom: parent.bottom; anchors.right: parent.right
            spacing: 8
            Text {
                anchors.verticalCenter: parent.verticalCenter
                // (the room the two buttons leave; none: no words rather than broken ones)
                width: Math.max(0, right.width - cancelButton.width - makeButton.width - 16)
                visible: width >= 80
                horizontalAlignment: Text.AlignRight; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                text: page.busy ? qsTr("Making it… (the image downloads first if it isn’t here)") : page.problem
                color: page.busy ? Theme.c.muted : Look.tone("warn").ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
            PushButton { id: cancelButton; text: qsTr("Cancel"); onClicked: win.back() }
            PushButton { id: makeButton; text: qsTr("Make and start"); primary: true; enabled: page.problem === "" && !page.busy; onClicked: {
                    const go = () => { page.busy = true; Lockers.create(page.spec) }
                    if (Lockers.hasImage(page.spec.image)) go()
                    else win.whenDownloading(page.spec.image, "", go)
                } }
        }
    }
}
