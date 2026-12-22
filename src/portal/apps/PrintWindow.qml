import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Print
import Zirah.PortalApps

// Print for store apps (the Print portal, print.h): Zirah's one print sheet
// in a window of its own, drawn as Zirah apps draw theirs: the theme's
// backdrop with the pages and the choices floating on it as two panels.
// "settings": the app asked first (GTK's PreparePrint) and makes its pages
// after Print; "document": the app's finished pages, drawn by Zirah's safe
// PDF reader.
Window {
    id: win
    width: 1000; height: 700
    minimumWidth: 820; minimumHeight: 560
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: appName !== "" ? qsTr("Print · %1").arg(appName) : qsTr("Print")

    property QtObject answer: null
    property string mode: "document"
    property string documentTitle: ""
    property string document: ""
    property string acceptLabel: ""
    property string appName: ""
    property string appIcon: ""
    property var choices: ({})

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    property bool answered: false
    function give(result) {
        if (answered) return
        answered = true
        if (answer) answer.give(result)
    }
    onClosing: if (!answered) give({ cancelled: true })

    // The window's commands (src/ui/CommandList.qml): the menu button's card (F10),
    // the top bar's menus. The sheet's buttons are its own (PrintSheet.qml, which has
    // no keys of its own): these are what can be done from here.
    CommandList {
        id: commands
        window: win
        appName: qsTr("Print")
        helpAbout: "app:org.zirah.FilePicker"
        menus: [commands.stdMenu("file")]
        entries: () => {
            const ready = !sheet.sending && !sheet.waitingFinal && sheet.printer !== ""
                          && (sheet.mode === "settings" || (sheet.document !== "" && !sheet.making && sheet.chosen.length > 0))
                          && !sheet.saving
            return [
                commands.std("print", { label: sheet.toPdf ? qsTr("Save as PDF…") : (sheet.acceptLabel !== "" ? sheet.acceptLabel.replace(/_(.)/g, "$1") : qsTr("Print")),
                                        shortcut: "", enabled: ready,
                                        reason: sheet.saving ? qsTr("Type a name and choose Save") : sheet.printer === "" ? qsTr("Choose a printer") : sheet.sending ? qsTr("Sending…") : qsTr("Making the pages…") }),
                { id: "cancel", menu: "file", label: sheet.saving ? qsTr("Back") : qsTr("Cancel"), words: qsTr("close no") },
                { separator: true, menu: "file" },
                { id: "addPrinter", menu: "file", label: qsTr("Add a Printer…"), words: qsTr("printer settings new") } ]
        }
        onTriggered: (id) => win.run(id)
    }
    function run(id) {
        switch (id) {
        case "print": sheet.go(); break
        case "cancel": if (sheet.saving) sheet.saving = false; else sheet.cancel(); break
        case "addPrinter": sheet.addPrinter(); break
        }
    }

    Component.onCompleted: {
        sheet.mode = mode
        sheet.title = documentTitle
        sheet.appName = appName
        sheet.appIcon = appIcon
        sheet.acceptLabel = acceptLabel
        sheet.papers = ["A4", "Letter", "A5"]
        if (choices.paper) sheet.paper = choices.paper
        if (choices.landscape !== undefined) sheet.landscape = choices.landscape
        if (choices.copies) sheet.copies = choices.copies
        if (choices.sides) sheet.sides = choices.sides
        if (choices.colour !== undefined) sheet.colour = choices.colour
        if (choices.printer) sheet.printer = choices.printer
        sheet.document = document
        sheet.start()
        if (choices.copies) sheet.copies = choices.copies
        // --demo print --choices: the board's steps
        if (choices.numberUp) sheet.numberUp = choices.numberUp
        if (choices.pages) sheet.pages = choices.pages
        if (choices.ranges) sheet.ranges = choices.ranges
        if (choices.currentPage !== undefined) sheet.currentPage = choices.currentPage
    }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            commands: commands
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        PrintSheet {
            id: sheet
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: frame.width - 2 * frame.gap
            height: frame.height - y - frame.gap
            focus: true
            onFinished: (r) => win.give(r)
        }

        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
    }
}
