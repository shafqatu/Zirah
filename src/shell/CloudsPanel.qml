import QtQuick
import Zirah.Ui
import Zirah.Shell
import Zirah.Clouds

// The panel under the top bar's cloud capsule (CloudsLight.qml): what goes
// up to each cloud drive, with Pause, and what needs the person: files
// changed in two places, a sign-in that ran out, a drive that's full. Each
// opens Files at the right place (or Control Panel › Accounts to sign in).
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property bool shown: Shell.openPanel === "clouds"
    readonly property color accent: mono ? t.text : t.accent
    readonly property color warn: mono ? t.text : (t.night || t.style === "glass" ? "#FBBF24" : "#B45309")
    readonly property var drives: Clouds.drives.filter((d) => d.on)
    readonly property var uploading: drives.filter((d) => (d.queue || []).length > 0)
    // Needs-you items, each {title, words, path (Files) or accounts: true}
    readonly property var needs: {
        const out = []
        for (const d of drives) {
            for (const c of (d.conflicts || []))
                out.push({ title: c.name, words: qsTr("Changed in two places, in %1").arg(d.name), path: c.mine || c.path, icon: "M12 4l9 16H3z M12 10v4 M12 17h.01" })
            if (d.status === "needs" || d.status === "error")
                out.push({ title: d.name, words: d.status === "needs" ? (d.problem || qsTr("Sign in again")) : (d.problem || qsTr("Needs you")),
                           accounts: d.status === "needs", path: d.mount, icon: "M8 11V8a4 4 0 0 1 8 0v3 M6 11h12v9H6z" })
            const q = d.quota || {}
            const free = q.free !== undefined ? q.free : (q.total || 0) - (q.used || 0)
            if (q.total > 0 && free < 200e6)
                out.push({ title: d.name, words: qsTr("Full: %1 free. New files can’t go up.").arg(Clouds.sizeText(Math.max(0, free))), path: d.mount, icon: "M4 6h16v12H4z M8 10h8" })
        }
        return out
    }
    width: 380
    height: col.implicitHeight + 28
    focus: true
    Keys.onEscapePressed: Shell.togglePanel("clouds")

    component Label: Text { color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.3 }

    Column {
        id: col
        x: 16; y: 14
        width: parent.width - 32
        spacing: 12

        Item {
            width: parent.width; height: head.implicitHeight
            Text {
                id: head
                text: qsTr("Cloud drives")
                color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
            }
            Text {
                anchors.right: parent.right; anchors.baseline: head.baseline
                text: qsTr("Open Files")
                color: panel.accent; font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                MouseArea {
                    anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor
                    onClicked: { Clouds.showInFiles(Clouds.mountRoot); Shell.togglePanel("clouds") }
                }
            }
        }

        // ---- Needs you
        Label { visible: panel.needs.length > 0; text: qsTr("NEEDS YOU") }
        Repeater {
            model: panel.needs
            delegate: Rectangle {
                required property var modelData
                width: col.width; height: needCol.implicitHeight + 16
                radius: panel.square ? 0 : 9
                color: needMouse.containsMouse ? Qt.alpha(panel.t.text, 0.08) : Qt.alpha(panel.t.text, 0.04)
                border.width: 1
                border.color: panel.mono ? panel.t.text : Qt.alpha(panel.warn, 0.45)
                PathIcon { id: needIcon; x: 10; y: 10; size: 18; lineWidth: 2; path: modelData.icon; color: panel.warn }
                Column {
                    id: needCol
                    anchors.left: needIcon.right; anchors.leftMargin: 10; anchors.right: parent.right; anchors.rightMargin: 10
                    y: 8; spacing: 1
                    Text { width: parent.width; elide: Text.ElideMiddle; text: modelData.title; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.words; color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                MouseArea {
                    id: needMouse
                    anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (modelData.accounts) Clouds.openAccounts("")
                        else Clouds.showInFiles(modelData.path)
                        Shell.togglePanel("clouds")
                    }
                }
                Accessible.role: Accessible.Button
                Accessible.name: modelData.title + ": " + modelData.words
            }
        }

        // ---- Going up
        Label { visible: panel.uploading.length > 0; text: Clouds.paused ? qsTr("PAUSED") : (Clouds.metered || !Clouds.online) ? qsTr("WAITING") : qsTr("GOING UP") }
        Repeater {
            model: panel.uploading
            delegate: Column {
                required property var modelData
                width: col.width; spacing: 5
                Item {
                    width: parent.width; height: upName.implicitHeight
                    Text {
                        id: upName
                        width: parent.width - upSize.implicitWidth - 8; elide: Text.ElideRight
                        text: modelData.name
                        color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text {
                        id: upSize
                        anchors.right: parent.right; anchors.baseline: upName.baseline
                        text: ((modelData.queue || []).length === 1 ? qsTr("1 file") : qsTr("%1 files").arg((modelData.queue || []).length)) + " · " + Clouds.sizeText(modelData.queuedBytes || 0)
                        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Repeater {
                    model: (modelData.queue || []).slice(0, 3)
                    delegate: Item {
                        required property var modelData
                        width: col.width; height: 20
                        PathIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 12; lineWidth: 2
                            // Going up now: the arrow; held (paused): two bars; next in line: a faint arrow
                            path: !modelData.uploading && Clouds.paused ? "M9 6v12 M15 6v12" : "M12 19V6 M6.5 11.5L12 6l5.5 5.5"
                            color: modelData.uploading ? panel.accent : panel.t.muted
                        }
                        Text {
                            x: 18; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 18; elide: Text.ElideMiddle
                            text: String(modelData.name).split("/").pop()
                            color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
                        }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: { Clouds.showInFiles(parent.parent.modelData.mount + "/" + modelData.name); Shell.togglePanel("clouds") }
                        }
                    }
                }
            }
        }
        Row {
            visible: panel.uploading.length > 0
            spacing: 8
            PushButton {
                text: Clouds.paused ? qsTr("Resume") : qsTr("Pause")
                fontSize: 12; padding: 12
                onClicked: Clouds.ask("pause", { on: !Clouds.paused }, () => {})
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: col.width - 100; wrapMode: Text.Wrap
                text: Clouds.paused ? qsTr("Changes stay here until you resume.")
                      : Clouds.metered ? qsTr("This network is metered: uploads wait for another one.")
                      : !Clouds.online ? qsTr("No internet: changes go up when it’s back.")
                      : qsTr("Your changes go up a few seconds after you stop.")
                color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
        Text {
            visible: panel.needs.length === 0 && panel.uploading.length === 0
            width: col.width; wrapMode: Text.Wrap
            text: qsTr("Everything is up to date.")
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }
}
