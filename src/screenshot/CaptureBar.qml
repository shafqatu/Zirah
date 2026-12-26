import QtQuick
import Zirah.Ui

// The capture bar, as on the Screenshot board: Cancel; what to take (Area,
// Window, Screen, Scrolling | Text, Colour | Record); Timer; Options; and the
// main button (Capture, Copy text, Done, Record…). Its drop-up menus open
// above it, or below it when the bar sits at the top of the screen.
Item {
    id: bar
    property bool ctrl: false             // Ctrl held: the picture is only copied
    property bool menusBelow: false
    readonly property var t: Theme.t
    readonly property string mode: ScreenshotApp.mode
    readonly property string purpose: ScreenshotApp.purpose
    readonly property bool menuOpen: timerMenu.visible || optionsMenu.visible || whatMenu.visible
    implicitWidth: row.implicitWidth + 20
    implicitHeight: row.implicitHeight + 16
    width: implicitWidth
    height: implicitHeight
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Screenshot")

    function closeMenus() { timerMenu.close(); optionsMenu.close(); whatMenu.close() }
    function openMenu(menu, button) {
        const was = menu.visible
        closeMenus()
        if (was) return
        menu.x = Math.max(0, Math.min(button.x + row.x - 4, bar.width - menu.width))
        menu.y = bar.menusBelow ? bar.height + 8 : -menu.height - 8
        menu.visible = true
    }

    readonly property var icons: ({
        area: "M4 9V4h5 M15 4h5v5 M20 15v5h-5 M9 20H4v-5",
        window: "M3 5h18v14H3z M3 9h18",
        screen: "M3 4h18v12H3z M8 20h8 M12 16v4",
        scrolling: "M6 3h12v18H6z M12 8v8 M9 13l3 3 3-3",
        text: "M4 9V4h5 M15 4h5v5 M20 15v5h-5 M9 20H4v-5 M9 9h6 M12 9v7",
        colour: "M20.5 3.5a2.1 2.1 0 0 0-3 0L14 7l-1.5-1.5-1.5 1.5 6 6 1.5-1.5L17 10l3.5-3.5a2.1 2.1 0 0 0 0-3z M12.5 8.5L5 16v3h3l7.5-7.5",
        record: "M12 4a8 8 0 1 0 0 16 8 8 0 0 0 0-16z"
    })
    readonly property var labels: ({
        area: qsTr("Area"), window: qsTr("Window"), screen: qsTr("Screen"), scrolling: qsTr("Scrolling"),
        text: qsTr("Text"), colour: qsTr("Colour"), record: qsTr("Record")
    })
    readonly property string goLabel: {
        if (mode === "colour") return purpose === "pickColour" ? qsTr("Pick") : qsTr("Done")
        if (mode === "text") return qsTr("Copy text")
        if (mode === "record") return qsTr("Record")
        if (mode === "scrolling") return qsTr("Start")
        if (purpose === "pickArea") return qsTr("Share")
        return bar.ctrl || ScreenshotApp.copyOnly ? qsTr("Copy") : qsTr("Capture")
    }

    Glass {
        anchors.fill: parent
        kind: "pop"
        fill: Look.panel
        radius: Look.barR
    }
    // The bar's background takes clicks, so they don't start a selection behind it
    MouseArea { anchors.fill: parent; onPressed: bar.closeMenus() }

    // A secondary button with an optional icon and a chevron (Timer, Options)
    // (An inline component can't see this file's ids, so it reads the theme itself)
    component BarButton: Item {
        id: b
        property string text: ""
        property string icon: ""
        property bool open: false
        property bool below: false        // its menu drops down (the bar is at the top)
        readonly property var t: Theme.t
        signal clicked()
        implicitWidth: content.implicitWidth + 20
        implicitHeight: 34
        Accessible.role: Accessible.ButtonMenu
        Accessible.name: text
        Rectangle {
            anchors.fill: parent
            radius: Look.btnR
            border.width: 1
            border.color: b.t.sBorder
            gradient: Gradient {
                GradientStop { position: 0; color: b.t.sBg }
                GradientStop { position: 1; color: b.t.sBg2 }
            }
            Rectangle {
                anchors.fill: parent; radius: parent.radius
                color: bm.pressed || b.open ? b.t.press : (bm.containsMouse ? b.t.hover : "transparent")
            }
        }
        Row {
            id: content
            anchors.centerIn: parent
            spacing: 6
            PathIcon {
                visible: b.icon !== ""
                anchors.verticalCenter: parent.verticalCenter
                size: 15; lineWidth: 2.2; path: b.icon; color: b.t.sText
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: b.text
                color: b.t.sText
                font.family: b.t.font
                font.pixelSize: Theme.fs(12.5)
            }
            PathIcon {
                anchors.verticalCenter: parent.verticalCenter
                size: 12; lineWidth: 2.6
                path: "M6 9l6 6 6-6"      // as on the board, whichever way the menu opens
                color: b.t.sText
            }
        }
        MouseArea { id: bm; anchors.fill: parent; hoverEnabled: true; onClicked: b.clicked() }
    }

    Row {
        id: row
        x: 10; y: 8
        spacing: 10

        // Cancel
        Item {
            width: 34; height: 34
            anchors.verticalCenter: parent.verticalCenter
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Cancel")
            Rectangle {
                anchors.fill: parent
                radius: Look.btnR
                color: closeMouse.pressed ? bar.t.press : (closeMouse.containsMouse ? bar.t.hover : Look.closeBg)
                border.width: Look.mono ? 1 : 0
                border.color: Look.closeBorder
            }
            PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.6; path: "M6 6l12 12 M18 6L6 18"; color: bar.t.text }
            MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: ScreenshotApp.cancel() }
            HoverTip { target: closeMouse; hovered: closeMouse.containsMouse; text: qsTr("Cancel") + " (Esc)" }
        }

        // What to take
        Rectangle {
            visible: ScreenshotApp.modes.length > 1
            anchors.verticalCenter: parent.verticalCenter
            width: modesRow.implicitWidth + 6
            height: modesRow.implicitHeight + 6
            radius: Look.segR
            color: bar.t.segBg
            border.width: bar.t.segBorder === "transparent" ? 0 : 1
            border.color: bar.t.segBorder
            Accessible.role: Accessible.PageTabList
            Accessible.name: qsTr("What to take")
            Row {
                id: modesRow
                x: 3; y: 3
                spacing: 2
                Repeater {
                    model: ScreenshotApp.modes
                    delegate: Item {
                        required property string modelData
                        width: modelData === "|" ? 9 : tile.implicitWidth
                        height: 50
                        Rectangle {
                            visible: parent.modelData === "|"
                            anchors.centerIn: parent
                            width: 1; height: 30
                            color: Look.segLine
                        }
                        ModeTile {
                            id: tile
                            visible: parent.modelData !== "|"
                            mode: parent.modelData
                            label: bar.labels[mode] || ""
                            icon: bar.icons[mode] || ""
                            dot: mode === "record"
                            on: mode === bar.mode
                            onPicked: { bar.closeMenus(); ScreenshotApp.setMode(mode) }
                        }
                    }
                }
            }
        }

        // Record: what to record
        BarButton {
            id: whatButton
            below: bar.menusBelow
            visible: bar.mode === "record"
            anchors.verticalCenter: parent.verticalCenter
            text: ({ area: qsTr("Record: Area"), window: qsTr("Record: A window"), screen: qsTr("Record: The screen") })[ScreenshotApp.recordWhat] || ""
            open: whatMenu.visible
            onClicked: bar.openMenu(whatMenu, whatButton)
        }
        BarButton {
            id: timerButton
            below: bar.menusBelow
            visible: bar.mode !== "colour" && bar.mode !== "text" && bar.mode !== "scrolling" && bar.purpose === ""
            anchors.verticalCenter: parent.verticalCenter
            icon: "M12 8v4l2.5 2 M12 21a8 8 0 1 0 0-16 8 8 0 0 0 0 16z M10 2h4"
            text: ShotSettings.timer > 0 ? qsTr("Timer: %1 s").arg(ShotSettings.timer) : qsTr("Timer: Off")
            open: timerMenu.visible
            onClicked: bar.openMenu(timerMenu, timerButton)
        }
        BarButton {
            id: optionsButton
            below: bar.menusBelow
            visible: bar.purpose === "" && bar.mode !== "colour"
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Options")
            open: optionsMenu.visible
            onClicked: bar.openMenu(optionsMenu, optionsButton)
        }
        FButton {
            id: goButton
            anchors.verticalCenter: parent.verticalCenter
            height: 34
            padding: 18
            text: bar.goLabel
            primary: true
            onClicked: { bar.closeMenus(); ScreenshotApp.take(bar.ctrl) }
            HoverHandler { id: goHover }
            HoverTip { target: goButton; hovered: goHover.hovered; text: goButton.text + " (Enter)" }
        }
    }

    BarMenu {
        id: timerMenu
        menuWidth: 180
        rows: [
            { id: "0", label: qsTr("Off"), checked: ShotSettings.timer === 0 },
            { id: "3", label: qsTr("3 seconds"), checked: ShotSettings.timer === 3 },
            { id: "5", label: qsTr("5 seconds"), checked: ShotSettings.timer === 5 },
            { id: "10", label: qsTr("10 seconds"), checked: ShotSettings.timer === 10 }
        ]
        onChosen: (id) => ShotSettings.set("timer", parseInt(id))
    }
    BarMenu {
        id: whatMenu
        menuWidth: 200
        rows: [
            { id: "area", label: qsTr("An area"), checked: ScreenshotApp.recordWhat === "area" },
            { id: "window", label: qsTr("A window"), checked: ScreenshotApp.recordWhat === "window" },
            { id: "screen", label: qsTr("The whole screen"), checked: ScreenshotApp.recordWhat === "screen" }
        ]
        onChosen: (id) => ScreenshotApp.setRecordWhat(id)
    }
    BarMenu {
        id: optionsMenu
        menuWidth: 260
        readonly property var folders: [
            { value: ShotSettings.standardFolder("screenshots"), label: qsTr("Pictures › Screenshots") },
            { value: ShotSettings.standardFolder("desktop"), label: qsTr("Desktop") },
            { value: ShotSettings.standardFolder("documents"), label: qsTr("Documents") }
        ]
        rows: {
            const r = [{ heading: true, label: qsTr("Save to") }]
            let known = false
            for (const f of folders) {
                const on = ShotSettings.saveFolder === f.value
                known = known || on
                r.push({ id: "folder:" + f.value, label: f.label, checked: on })
            }
            // A folder chosen in Control Panel
            if (!known) r.push({ id: "folder:" + ShotSettings.saveFolder, label: ShotSettings.saveFolderLabel, checked: true })
            r.push({ separator: true })
            r.push({ id: "copyToo", label: qsTr("Copy to the clipboard too"), checked: ShotSettings.copyToo, keepOpen: true })
            r.push({ id: "pointer", label: qsTr("Show the pointer"), checked: ShotSettings.pointer, keepOpen: true })
            r.push({ id: "windowShadow", label: qsTr("Window shadow"), checked: ShotSettings.windowShadow, keepOpen: true })
            r.push({ id: "thumbnail", label: qsTr("Show the thumbnail"), checked: ShotSettings.thumbnail, keepOpen: true })
            if (bar.mode === "record") {
                r.push({ separator: true })
                r.push({ heading: true, label: qsTr("Recording") })
                r.push({ id: "microphone", label: qsTr("Microphone"), checked: ShotSettings.microphone, keepOpen: true })
                r.push({ id: "appSound", label: qsTr("Sound from apps"), checked: ShotSettings.appSound, keepOpen: true })
                r.push({ id: "showClicks", label: qsTr("Show clicks"), checked: ShotSettings.showClicks, keepOpen: true })
            }
            return r
        }
        onChosen: (id) => {
            if (id.startsWith("folder:")) ShotSettings.set("saveFolder", id.slice(7))
            else ShotSettings.set(id, !ShotSettings[id])
        }
    }
}
