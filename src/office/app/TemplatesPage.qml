import QtQuick
import Zirah.Ui
import Zirah.Office

// Templates (the board "Templates made for Zirah"): letters, CVs, reports,
// budgets, planners and slides, each in Word's format and OpenDocument's;
// Zirah's carry no macros and no outside pictures. Using one makes a new
// file in Documents and opens it in the editor.
Item {
    id: page
    signal used(string path)
    signal cancelled()
    readonly property var t: Theme.t
    property string category: ""
    property string pickedId: ""
    property string format: ""
    readonly property var all: Office.templates || []
    readonly property var shown: all.filter(x => category === "" || x.category === category)
    readonly property var picked: { for (const x of all) if (x.id === pickedId) return x; return all.length ? all[0] : null }
    readonly property var formats: picked ? Object.keys(picked.files || {}) : []
    function pick(id) { pickedId = id; format = "" }
    readonly property string chosenFormat: format !== "" && formats.indexOf(format) >= 0 ? format : (formats.find(f => f === "docx" || f === "xlsx" || f === "pptx") || formats[0] || "")
    function previewOf(x) { const f = x.files || {}; return f.odt || f.ods || f.odp || f.docx || f.xlsx || f.pptx || "" }

    Item {
        id: left
        width: parent.width - detail.width - 1; height: parent.height
        Column {
            x: 24; y: 16
            Text { text: qsTr("Templates"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
            Text { text: qsTr("Made for Zirah, in Word and OpenDocument formats"); color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        }
        Segmented {
            x: 24; y: 70
            options: [{ label: qsTr("All"), value: "" }, { label: qsTr("Letters"), value: "letters" }, { label: qsTr("CVs"), value: "cvs" },
                      { label: qsTr("Reports"), value: "reports" }, { label: qsTr("Budgets"), value: "budgets" }, { label: qsTr("Slides"), value: "slides" },
                      { label: qsTr("Yours"), value: "mine" }]
            current: page.category
            onPicked: (v) => page.category = v
        }
        GridView {
            id: grid
            x: 18; y: 110
            width: parent.width - 36; height: parent.height - y - 44
            clip: true
            cellWidth: Math.floor(width / Math.max(1, Math.floor(width / 160))); cellHeight: 200
            model: page.shown
            delegate: Item {
                width: grid.cellWidth; height: grid.cellHeight
                readonly property bool current: page.picked && page.picked.id === modelData.id
                Accessible.role: Accessible.Button
                Accessible.name: modelData.title
                Rectangle {
                    x: 8; y: 4; width: parent.width - 16; height: 150
                    radius: Look.boxR
                    color: "#FFFFFF"
                    border.width: parent.current ? 2 : 1
                    border.color: parent.current ? Look.accent : Look.cardBorder
                    Image {
                        anchors.fill: parent; anchors.margins: 8
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        sourceSize: Qt.size(256, 256)
                        source: page.previewOf(modelData) ? "image://officethumb/0/" + encodeURIComponent(page.previewOf(modelData)) : ""
                    }
                }
                Row {
                    x: 10; y: 162; spacing: 6
                    OfficeIcon { size: 16; kind: modelData.kind }
                    Text { width: grid.cellWidth - 44; elide: Text.ElideRight; text: modelData.title; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: parent.parent.current ? Font.DemiBold : Font.Normal }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.pick(modelData.id); onDoubleClicked: { page.pick(modelData.id); useButton.clicked() } }
            }
        }
        Row {
            x: 24; anchors.bottom: parent.bottom; anchors.bottomMargin: 14; spacing: 6
            PathIcon { size: 13; lineWidth: 2; path: Look.icons.info; color: page.t.muted; anchors.verticalCenter: parent.verticalCenter }
            Text {
                width: left.width - 70; elide: Text.ElideRight
                text: qsTr("Your own templates: any document you put in Documents › Templates shows here too. Zirah’s templates never carry macros.")
                color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
    Rectangle { x: left.width; width: 1; height: parent.height; color: Look.line }

    // ---- the one picked ----
    Item {
        id: detail
        anchors.right: parent.right
        width: Math.min(330, parent.width * 0.36); height: parent.height
        Column {
            x: 18; y: 18; width: parent.width - 36
            spacing: 10
            Rectangle {
                width: parent.width; height: 230
                color: "#FFFFFF"; radius: Look.boxR
                border.width: 1; border.color: Look.cardBorder
                Image {
                    anchors.fill: parent; anchors.margins: 10
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    sourceSize: Qt.size(512, 512)
                    source: page.picked && page.previewOf(page.picked) ? "image://officethumb/0/" + encodeURIComponent(page.previewOf(page.picked)) : ""
                }
            }
            Text { text: page.picked ? page.picked.title : ""; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: page.picked ? page.picked.description || "" : ""; color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            Row {
                spacing: 6
                Chip { visible: !!page.picked && page.picked.zirah; text: qsTr("Zirah template"); kind: "none" }
                Chip { visible: !!page.picked && page.picked.zirah; text: qsTr("No macros"); kind: "ok" }
            }
            Text { visible: !!page.picked && !!page.picked.fonts; text: page.picked ? qsTr("Fonts: %1").arg(page.picked.fonts || "") : ""; color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            Text { text: qsTr("Save as"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; topPadding: 4 }
            Repeater {
                model: page.formats
                delegate: Rectangle {
                    readonly property bool on: page.chosenFormat === modelData
                    readonly property bool ms: modelData === "docx" || modelData === "xlsx" || modelData === "pptx"
                    width: detail.width - 36; height: 50
                    radius: Look.boxR
                    color: on ? Look.accentSoft : Look.card
                    border.width: 1; border.color: on ? Look.accent : Look.cardBorder
                    Rectangle {
                        x: 12; anchors.verticalCenter: parent.verticalCenter
                        width: 14; height: 14; radius: Look.square ? 0 : 7
                        color: "transparent"; border.width: 1.5; border.color: parent.on ? Look.accent : page.t.muted
                        Rectangle { anchors.centerIn: parent; width: 6; height: 6; radius: Look.square ? 0 : 3; color: Look.accent; visible: parent.parent.on }
                    }
                    Column {
                        x: 36; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 46
                        Text { text: Look.formatWord(modelData) + " (." + modelData + ")"; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: parent.parent.ms ? qsTr("Best when you send it to Office users") : qsTr("The open standard; LibreOffice’s own"); color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.format = modelData }
                }
            }
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 18
            anchors.bottom: parent.bottom; anchors.bottomMargin: 16
            spacing: 8
            PushButton { text: qsTr("Cancel"); onClicked: page.cancelled() }
            PushButton {
                id: useButton
                primary: true
                enabled: !!page.picked && page.chosenFormat !== ""
                text: qsTr("Use this template")
                onClicked: {
                    const file = (page.picked.files || {})[page.chosenFormat]
                    const made = Office.useTemplate(file, page.picked.title)
                    if (made !== "") page.used(made)
                }
            }
        }
    }
}
