import QtQuick
import Zirah.Ui
import Zirah.Office

// Getting the editor (the board "The editor arrives as an add-on"): the first
// time someone edits, Zirah fetches its signed LibreOffice add-on, checks the
// signature and adds it to the running system, no restart; what it brings,
// and what it never does.
Item {
    id: page
    signal done()
    readonly property var t: Theme.t
    readonly property var ed: Office.editor
    readonly property string state: ed.state || "none"
    readonly property int progress: state === "on" ? 100 : (ed.progress || 0)
    readonly property real sizeMB: ed.downloadSize ? ed.downloadSize / 1048576 : 124
    readonly property int step: state === "on" ? 3 : state === "installing" ? (progress >= 100 ? 2 : (progress >= 96 ? 1 : 0)) : -1
    readonly property string pendingName: Office.pending.indexOf("edit:") === 0 ? Office.pending.slice(5).split("/").pop() : ""

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 24; y: 16; width: flick.width - 48
            spacing: 14
            Column {
                Text { text: qsTr("Zirah Office"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                Text { text: Office.today(); color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            }

            // ---- the hero ----
            Rectangle {
                id: hero
                width: parent.width; height: 170
                radius: Look.heroR
                readonly property var d: Look.deep(Look.mono ? "#000000" : "#1D4ED8")
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: hero.d.a }
                    GradientStop { position: 1; color: hero.d.b }
                }
                border.width: Look.mono ? 1 : 0; border.color: "#000000"
                // The ring
                Item {
                    id: ring
                    x: 22; anchors.verticalCenter: parent.verticalCenter
                    width: 96; height: 96
                    Canvas {
                        anchors.fill: parent
                        property real p: page.progress
                        onPChanged: requestPaint()
                        onPaint: {
                            const g = getContext("2d")
                            g.reset()
                            g.lineWidth = 7
                            g.strokeStyle = Qt.rgba(1, 1, 1, 0.22)
                            g.beginPath(); g.arc(48, 48, 42, 0, Math.PI * 2); g.stroke()
                            g.strokeStyle = "#FFFFFF"
                            g.lineCap = Look.square ? "butt" : "round"
                            g.beginPath(); g.arc(48, 48, 42, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * Math.max(0.001, p / 100)); g.stroke()
                        }
                    }
                    OfficeIcon { anchors.centerIn: parent; kind: "office"; size: 46 }
                }
                Column {
                    x: ring.x + ring.width + 22; y: 22
                    width: parent.width - x - 22
                    spacing: 6
                    Text {
                        text: page.state === "on" ? qsTr("The editor is here") : qsTr("Getting the editor for Zirah Office")
                        color: hero.d.text; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        color: hero.d.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                        text: page.state === "on" ? qsTr("LibreOffice %1 from Debian, walled by Zirah. Editing works now, no restart.").arg(page.ed.driver || "26.8")
                            : page.state === "installing" ? qsTr("LibreOffice 26.8 from Debian, walled by Zirah · %1 of %2 MB · then it’s ready, no restart")
                                                              .arg(Math.round(page.sizeMB * page.progress / 100)).arg(Math.round(page.sizeMB))
                            : page.state === "unavailable" ? qsTr("This version of Zirah has no editor add-on published yet. Looking at files works without it.")
                            : qsTr("LibreOffice 26.8 from Debian, walled by Zirah · about %1 MB to download · ready without a restart").arg(Math.round(page.sizeMB))
                    }
                    // The steps
                    Row {
                        spacing: 8
                        topPadding: 6
                        Repeater {
                            model: [qsTr("Download"), qsTr("Check signature"), qsTr("Add it"), qsTr("Ready")]
                            delegate: Rectangle {
                                readonly property bool doneStep: index < page.step || page.state === "on"
                                readonly property bool now: index === page.step && page.state !== "on"
                                width: stepText.implicitWidth + 26; height: 26
                                radius: Look.square ? 0 : 13
                                color: now ? Qt.rgba(1, 1, 1, 0.95) : (doneStep ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(1, 1, 1, 0.08))
                                border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.35)
                                Text {
                                    id: stepText
                                    anchors.centerIn: parent
                                    text: (parent.doneStep ? "✓ " : "") + modelData
                                    color: parent.now ? (Look.mono ? "#000000" : "#1E3A8A") : "#FFFFFF"
                                    font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: parent.now ? Font.DemiBold : Font.Normal
                                }
                            }
                        }
                    }
                }
                Row {
                    anchors.right: parent.right; anchors.rightMargin: 20
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 16
                    spacing: 8
                    PushButton {
                        visible: page.state === "none" || page.state === "bad" || page.state === "unavailable"
                        enabled: !page.ed.asking && page.state !== "unavailable"
                        primary: true
                        text: page.ed.asking ? qsTr("Waiting for the password…") : qsTr("Get the editor")
                        onClicked: Office.getEditor()
                    }
                    PushButton {
                        visible: page.state === "on" && page.pendingName !== ""
                        primary: true
                        text: qsTr("Open “%1”").arg(page.pendingName)
                        onClicked: { Office.runPending(); page.done() }
                    }
                    PushButton {
                        visible: page.state === "on" && page.pendingName === ""
                        text: qsTr("Back to my files")
                        onClicked: page.done()
                    }
                }
            }
            Text {
                visible: !!page.ed.error
                width: parent.width; wrapMode: Text.Wrap
                text: page.ed.error || ""
                color: page.t.danger; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Text {
                visible: page.state !== "on" && page.pendingName !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("“%1” opens in the editor as soon as it’s here.").arg(page.pendingName)
                color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            }

            // ---- what you get, and what it never does ----
            Row {
                width: parent.width
                spacing: 14
                Repeater {
                    model: [
                        { head: qsTr("What you get"), tone: "ok", icon: "check", items: [
                            [qsTr("Writer, Calc, Impress, Draw"), qsTr("documents, sheets, slides, drawings")],
                            [qsTr("Word, Excel, PowerPoint files"), qsTr("open and save as .docx, .xlsx, .pptx")],
                            [qsTr("OpenDocument"), qsTr(".odt, .ods, .odp: LibreOffice’s own")],
                            [qsTr("Fonts that match Office’s widths"), qsTr("Carlito for Calibri, Caladea for Cambria")],
                            [qsTr("Updates with Zirah"), qsTr("Debian’s security fixes arrive with Zirah’s updates")]] },
                        { head: qsTr("What it never does"), tone: "bad", icon: "close", items: [
                            [qsTr("Go online"), qsTr("its own empty network")],
                            [qsTr("Run macros"), qsTr("Basic, Python and VBA all off, and locked")],
                            [qsTr("Read hidden files"), qsTr("keys, passwords, other apps’ data")],
                            [qsTr("Start programs"), qsTr("links go through Zirah’s “Open this?”")],
                            [qsTr("Java or databases"), qsTr("Base and Java left out: smaller, fewer bugs")]] }]
                    delegate: Rectangle {
                        width: (col.width - 14) / 2; height: listCol.implicitHeight + 28
                        radius: Look.boxR + 2
                        color: Look.card; border.width: 1; border.color: Look.cardBorder
                        Column {
                            id: listCol
                            x: 14; y: 14; width: parent.width - 28; spacing: 9
                            Text { text: modelData.head; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Repeater {
                                model: modelData.items
                                delegate: Row {
                                    spacing: 8
                                    Rectangle {
                                        width: 18; height: 18; radius: Look.square ? 0 : 9
                                        color: Look.mono ? "#FFFFFF" : Look.tone(listCol.parent.tone).soft; border.width: Look.mono ? 1 : 0
                                        PathIcon { anchors.centerIn: parent; size: 11; lineWidth: 2.6; path: Look.icons[listCol.parent.icon]; color: Look.tone(listCol.parent.tone).ink }
                                    }
                                    Text {
                                        width: listCol.width - 26; wrapMode: Text.Wrap
                                        textFormat: Text.StyledText
                                        text: "<b>" + modelData[0] + "</b>  " + modelData[1]
                                        color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                                    }
                                }
                            }
                        }
                        readonly property string tone: modelData.tone
                        readonly property string icon: modelData.icon
                    }
                }
            }
            // ---- then, in Control Panel ----
            Rectangle {
                width: parent.width; height: 58
                radius: Look.boxR + 2
                color: Look.card; border.width: 1; border.color: Look.cardBorder
                Rectangle {
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    width: 30; height: 30; radius: Look.square ? 0 : 8
                    color: Look.accentSoft
                    PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 1.9; path: Look.icons.box; color: Look.accent }
                }
                Column {
                    x: 56; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 260
                    Text { text: qsTr("Then in Control Panel › Software: “Office editor (LibreOffice 26.8)”"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: qsTr("A Zirah add-on, about %1 MB to download, %2 MB on disk · Remove takes it away; your documents stay").arg(Math.round(page.sizeMB)).arg(page.ed.installedSize ? Math.round(page.ed.installedSize / 1048576) : 188)
                        color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Rectangle {
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    width: 170; height: 6; radius: Look.square ? 0 : 3
                    color: Look.lineSoft
                    Rectangle { width: parent.width * page.progress / 100; height: parent.height; radius: parent.radius; color: Look.accentFill }
                }
            }
            Row {
                spacing: 6
                PathIcon { size: 13; lineWidth: 2; path: Look.icons.eye; color: page.t.muted; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    text: qsTr("Meanwhile you can already look: Quick Look and the safe viewer show what’s in office files without the editor.")
                    color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
    }
}
