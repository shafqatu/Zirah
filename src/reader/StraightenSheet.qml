import QtQuick
import Zirah.Ui
import Zirah.Reader

// Straighten a page whose content sits at an angle: a scan laid a little off
// the glass, a photographed page, a screenshot of something tilted. As the
// user's macOS PDFMason does it, in Zirah's look:
//   - the page as it is shown, turned live under a grid to line it up against;
//   - an angle slider (±15°), − and + by a tenth of a degree, and Auto: the
//     angle measured from the page's own lines of text;
//   - whether to enlarge the content so the corners the turn uncovers fall off
//     the page (it trims the page's outer edge; without it they are white).
// It opens already set to the measured angle, because the reason to open it is
// a page that is visibly tilted. The page's content is drawn again turned, so
// text stays text (PdfDocument::straightenPage, one undo step).
Sheet {
    id: sheet
    property var win
    property var doc: null
    property int page: 0
    property real degrees: 0
    property var measured: undefined          // a number, or undefined when there are no lines to measure
    property bool fillCorners: false
    readonly property real limit: 15
    readonly property var t: Theme.t
    title: qsTr("Straighten page %1").arg(page + 1)
    cardWidth: 560

    function start(p) {
        const pane = win.pane
        if (!pane || !pane.isPdf || !pane.ready) return
        doc = pane.doc
        page = (p === undefined || p < 0) ? pane.currentPage : p
        const m = doc.measuredAngle(page)
        measured = (m === undefined || m === null) ? undefined : m
        degrees = measured === undefined ? 0 : measured
        fillCorners = false
        open()
    }
    function setDegrees(v) { degrees = Math.max(-limit, Math.min(limit, Math.round(v * 10) / 10)) }
    function go() {
        if (Math.abs(degrees) < 0.05) { close(); return }
        const r = doc.straightenPage(page, degrees, fillCorners)
        close()
        if (!r.ok) win.toast(r.error)
        else win.note(qsTr("Page %1 straightened").arg(page + 1))
    }
    function signed(v) { return (v > 0 ? "+" : v < 0 ? "−" : "") + Math.abs(v).toFixed(1) + "°" }

    // The page, turned as it will be, under the grid
    Item {
        width: parent.width
        height: 330
        Rectangle {
            id: frame
            readonly property size pt: sheet.doc ? sheet.doc.pageSize(sheet.page) : Qt.size(612, 792)
            readonly property real k: Math.min((parent.width - 8) / Math.max(1, pt.width), (parent.height - 8) / Math.max(1, pt.height))
            width: Math.round(pt.width * k)
            height: Math.round(pt.height * k)
            anchors.centerIn: parent
            color: "#FFFFFF"
            clip: true
            Image {
                width: frame.width
                height: frame.height
                anchors.centerIn: parent
                asynchronous: true
                smooth: true
                fillMode: Image.Stretch
                source: sheet.visible && sheet.doc
                        ? "image://page/" + sheet.doc.docId + "/" + sheet.page + "/" + sheet.doc.pageRevision(sheet.page) + "/" + Math.round(frame.k * 2 * 1000)
                        : ""
                // QML turns clockwise for a positive angle; a page's angle is anticlockwise
                rotation: -sheet.degrees
                scale: sheet.fillCorners && sheet.doc ? sheet.doc.coverScale(sheet.page, sheet.degrees) : 1
            }
            // A light grid to line the page up against
            readonly property real step: Math.max(20, Math.min(width, height) / 12)
            readonly property color gridInk: Theme.c.mono ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(0.15, 0.39, 0.92, 0.3)
            Repeater {
                model: Math.max(0, Math.ceil(frame.width / frame.step))
                Rectangle { x: (index + 1) * frame.step; width: 1; height: frame.height; color: frame.gridInk }
            }
            Repeater {
                model: Math.max(0, Math.ceil(frame.height / frame.step))
                Rectangle { y: (index + 1) * frame.step; height: 1; width: frame.width; color: frame.gridInk }
            }
        }
        Rectangle {
            anchors.fill: frame
            color: "transparent"
            border.width: 1
            border.color: Theme.c.mono ? "#000000" : Qt.rgba(0.06, 0.09, 0.16, 0.25)
        }
    }

    // The angle
    Item {
        width: parent.width
        height: 32
        Text {
            id: angleLabel
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Angle")
            color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        FButton {
            id: minus
            anchors.left: angleLabel.right; anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: 34
            PathIcon { anchors.centerIn: parent; size: 14; lineWidth: Icons.stroke(size); path: Icons.minus; color: parent.t.sText }
            Accessible.name: qsTr("Turn clockwise by a tenth of a degree")
            onClicked: sheet.setDegrees(sheet.degrees - 0.1)
        }
        ValueSlider {
            id: slider
            anchors.left: minus.right; anchors.leftMargin: 8
            anchors.right: plus.left; anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            from: -sheet.limit; to: sheet.limit; step: 0.1
            centered: true
            value: sheet.degrees
            name: qsTr("Angle")
            onMoved: (v) => sheet.setDegrees(v)
        }
        FButton {
            id: plus
            anchors.right: value.left; anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: 34
            PathIcon { anchors.centerIn: parent; size: 14; lineWidth: Icons.stroke(size); path: Icons.plus; color: parent.t.sText }
            Accessible.name: qsTr("Turn anticlockwise by a tenth of a degree")
            onClicked: sheet.setDegrees(sheet.degrees + 0.1)
        }
        Text {
            id: value
            anchors.right: auto.left; anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            width: 50
            horizontalAlignment: Text.AlignRight
            text: sheet.signed(sheet.degrees)
            color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            font.features: { "tnum": 1 }
        }
        FButton {
            id: auto
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Auto")
            enabled: sheet.measured !== undefined
            onClicked: sheet.setDegrees(sheet.measured)
        }
    }
    CheckRow {
        width: parent.width
        text: qsTr("Enlarge to hide the corners")
        note: qsTr("Trims the page’s outer edge")
        checked: sheet.fillCorners
        onToggled: (on) => sheet.fillCorners = on
    }
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: sheet.measured === undefined
              ? qsTr("There are no lines of text on this page to measure. Line it up with the grid.")
              : qsTr("Measured from the lines on this page: %1. Adjust until they run along the grid.").arg(sheet.signed(sheet.measured))
        color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
    }
    Item { width: 1; height: 2 }
    Item {
        width: parent.width
        height: 32
        FButton { text: qsTr("Reset"); enabled: sheet.degrees !== 0; onClicked: sheet.degrees = 0 }
        Row {
            anchors.right: parent.right
            spacing: 8
            FButton { text: qsTr("Cancel"); onClicked: sheet.close() }
            FButton { text: qsTr("Straighten"); primary: true; enabled: Math.abs(sheet.degrees) >= 0.05; onClicked: sheet.go() }
        }
    }
}
