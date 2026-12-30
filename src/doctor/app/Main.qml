import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Doctor

// Zirah Doctor: a check-up that fixes what it can (boards DoctorMain,
// DoctorClean, DoctorAround). The window as USB Maker draws it: the look's
// backdrop, a sidebar (the doctor, the pages, the last check-up) and the page
// floating beside it as a panel.
Window {
    id: win
    width: 1080; height: 760
    minimumWidth: 760; minimumHeight: 480
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Zirah Doctor")

    // The desktop's look, live
    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property string page: Doctor.page
    Component.onCompleted: { visible = true; requestActivate() }

    Connections {
        target: Doctor
        function onShow() { win.show(); win.raise(); win.requestActivate() }
    }

    // ---- every command in one list (src/ui/CommandList.qml) ----
    function run(id) {
        if (id.startsWith("page:")) { Doctor.go(id.slice(5)); return }
        switch (id) {
        case "checkUp": Doctor.go("checkup"); Checkup.start(); break
        case "stopCheckUp": Checkup.stop(); break
        case "share": Doctor.shareWithFriend(); break
        case "showNames": Doctor.namesHidden = false; break
        case "monthly": Doctor.go("monthly"); break
        case "copies": Doctor.go("copies"); break
        case "temps": Doctor.go("temps"); break
        case "letGo": Doctor.go("log"); askLetGo(); break
        }
    }
    // Letting go before the 30 days are up can't be undone: always asked first
    function askLetGo() {
        confirmDialog.ask(qsTr("Let go of %1 for good?").arg(DoctorLog.held),
                          qsTr("What the log holds is removed now, instead of when its 30 days are up. It can’t be put back afterwards."),
                          qsTr("Let go now"),
                          () => DoctorLog.letGoNow(),
                          { danger: true })
    }
    // What the log did, or why it couldn't: the line at the foot of the window, whatever page is open
    Connections {
        target: DoctorLog
        function onSaid(text) { Doctor.say(text) }
    }
    CommandList {
        id: commands
        window: win
        appName: qsTr("Zirah Doctor")
        helpAbout: "app:org.zirah.Doctor"
        closeKey: "Ctrl+W"
        menus: [{ id: "doctor", title: qsTr("Check-up"), icon: DoctorLook.icons.steth }, commands.stdMenu("go"), commands.stdMenu("view")]
        entries: () => {
            const going = Checkup.running
            const pages = DoctorLook.pages.map((p, i) => ({ id: "page:" + p.id, menu: "go", label: p.label, shortcut: "Ctrl+" + (i + 1),
                                                          checked: DoctorLook.rowOf(win.page) === p.id }))
            return [
                { id: "checkUp", menu: "doctor", label: qsTr("Start a Check-up"), shortcut: "F5", enabled: !going,
                  reason: qsTr("A check-up is going on"), words: qsTr("check scan look over examine") },
                { id: "stopCheckUp", menu: "doctor", label: qsTr("Stop the Check-up"), enabled: going, reason: qsTr("No check-up is going on") },
                { separator: true, menu: "doctor" },
                { id: "copies", menu: "doctor", label: qsTr("Find Exact Copies"), words: qsTr("duplicates same files") },
                { id: "temps", menu: "doctor", label: qsTr("Temporary Files"), words: qsTr("temp junk leftovers") },
                { id: "monthly", menu: "doctor", label: qsTr("Monthly Check-up…"), words: qsTr("every month schedule timer") },
                { separator: true, menu: "doctor" },
                { id: "share", menu: "doctor", label: qsTr("Share with a Friend…"), words: qsTr("help between friends show") },
                { id: "showNames", menu: "doctor", label: qsTr("Show File Names Again"), enabled: Doctor.namesHidden,
                  reason: qsTr("File names are shown") },
                { id: "letGo", menu: "doctor", label: qsTr("Let Go of What the Log Holds…"), enabled: DoctorLog.heldBytes > 0,
                  reason: qsTr("The log holds nothing"), words: qsTr("delete free space for good") },
                ...pages
            ]
        }
        onTriggered: (id) => win.run(id)
    }
    // A command's menu name and key, for the tips of the buttons that run it (src/ui/HoverTip.qml)
    function tipOf(id) { return commands.tipOf(id) }
    Shortcut { sequence: "F5"; onActivated: win.run("checkUp") }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Repeater {
        model: DoctorLook.pages
        delegate: Item {
            required property var modelData
            required property int index
            Shortcut { sequence: "Ctrl+" + (index + 1); onActivated: win.run("page:" + modelData.id) }
        }
    }

    // A row in the sidebar: a page, with a count or a mark when it has something
    component NavRow: Rectangle {
        id: navRow
        property bool on: false
        property string label: ""
        property string icon: ""
        property string count: ""
        property string countWords: ""          // the count in words, the badge's tip
        property string command: ""             // its page's command: the tip names its key
        property bool alert: false
        signal activated()
        readonly property var t: Theme.t
        width: parent ? parent.width : 0
        height: 34
        radius: t.appRadius > 0 ? 7 : 0
        readonly property color flat: on ? t.selBg : (navMouse.containsMouse || activeFocus ? t.sideHover : "transparent")
        gradient: Gradient {
            GradientStop { position: 0; color: navRow.on && navRow.t.selGrad.length === 2 ? navRow.t.selGrad[0] : navRow.flat }
            GradientStop { position: 1; color: navRow.on && navRow.t.selGrad.length === 2 ? navRow.t.selGrad[1] : navRow.flat }
        }
        activeFocusOnTab: true
        Accessible.role: Accessible.PageTab
        Accessible.name: label + (count !== "" ? ", " + count : "")
        Accessible.selected: on
        Keys.onReturnPressed: activated()
        Keys.onSpacePressed: activated()
        PathIcon {
            x: 11; anchors.verticalCenter: parent.verticalCenter
            size: 16
            path: navRow.icon
            color: navRow.on ? navRow.t.selIcon : navRow.t.sideText
        }
        Text {
            x: 39; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - badge.width - 14
            elide: Text.ElideRight
            text: navRow.label
            color: navRow.on ? navRow.t.selText : navRow.t.sideText
            font.family: navRow.t.font; font.pixelSize: Theme.fs(13); font.weight: navRow.on ? Font.DemiBold : Font.Medium
        }
        Rectangle {
            id: badge
            visible: navRow.count !== ""
            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
            width: visible ? Math.max(20, badgeText.implicitWidth + 12) : 0; height: 18
            radius: Theme.c.square ? 0 : 9
            readonly property color ink: navRow.on ? navRow.t.selText : navRow.t.sideText
            color: navRow.alert ? (Theme.c.mono ? Theme.c.text : Theme.c.warn)
                                : Qt.rgba(Qt.color(ink).r, Qt.color(ink).g, Qt.color(ink).b, Theme.c.mono ? 0 : 0.12)
            border.width: Theme.c.mono && !navRow.alert ? 1 : 0
            border.color: ink
            Text {
                id: badgeText
                anchors.centerIn: parent
                text: navRow.count
                color: navRow.alert ? (Theme.c.mono ? Theme.c.bg : "#FFFFFF") : badge.ink
                font.family: navRow.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
            }
        }
        MouseArea { id: navMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: navRow.activated() }
        readonly property bool atBadge: badge.visible && navMouse.mouseX >= badge.x - 4
        HoverTip { target: navRow; hovered: navMouse.containsMouse && !navRow.atBadge; command: navRow.command }
        HoverTip { target: badge; hovered: navMouse.containsMouse && navRow.atBadge; text: navRow.countWords }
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
            radius: win.radius
            commands: commands
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        // ---- the sidebar: the doctor, the pages, the last check-up ----
        Panel {
            id: side
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 222
            height: frame.height - y - frame.gap
            Column {
                id: sideColumn
                x: 10; y: 14
                width: parent.width - 20
                spacing: 2
                Item {
                    width: parent.width; height: 54
                    AppIcon {
                        id: appMark
                        x: 4; anchors.verticalCenter: parent.verticalCenter
                        appId: "org.zirah.Doctor"
                        size: 40
                    }
                    Column {
                        anchors.left: appMark.right; anchors.leftMargin: 10
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: qsTr("Doctor")
                            color: win.t.sideText
                            font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: qsTr("Check-up and repair")
                            color: win.t.sideMuted
                            font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }
                Item { width: 1; height: 6 }
                Repeater {
                    model: DoctorLook.pages
                    delegate: NavRow {
                        required property var modelData
                        label: modelData.label
                        icon: modelData.icon
                        on: DoctorLook.rowOf(win.page) === modelData.id
                        count: modelData.id === "checkup" && Checkup.worthCount > 0 && !Checkup.running ? String(Checkup.worthCount) : ""
                        countWords: Checkup.worthCount === 1 ? qsTr("1 thing is worth a look") : qsTr("%n things are worth a look", "", Checkup.worthCount)
                        command: "page:" + modelData.id
                        alert: count !== ""
                        onActivated: Doctor.go(modelData.id)
                    }
                }
            }
            // A repair shop's Doctor: what the owner wrote about the fault, at the foot (board LendDesktop)
            Rectangle {
                id: fromOwner
                // (not over the pages in a short window)
                visible: Shop.on && Shop.note !== "" && y >= sideColumn.y + sideColumn.height + 8
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 12
                height: fromColumn.height + 20
                radius: DoctorLook.itemR
                color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.lent.soft
                border.width: DoctorLook.mono || DoctorLook.classic ? 1 : 0
                border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.lent.line
                Accessible.role: Accessible.Note
                Accessible.name: fromLabel.text + ": " + Shop.note
                Column {
                    id: fromColumn
                    x: 10; y: 10
                    width: parent.width - 20
                    spacing: 4
                    Row {
                        spacing: 6
                        PathIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 13; lineWidth: 2.4
                            path: DoctorLook.icons.key
                            color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.lent.ink
                        }
                        Text {
                            id: fromLabel
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("From %1").arg(Shop.ownerFirst)
                            font.capitalization: Font.AllUppercase
                            color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.lent.ink
                            font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                        }
                    }
                    Text {
                        width: parent.width
                        text: qsTr("“%1”").arg(Shop.note)
                        wrapMode: Text.Wrap
                        maximumLineCount: 8
                        elide: Text.ElideRight
                        color: DoctorLook.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
                    }
                }
            }
            // The last check-up and the monthly one, at the foot (a long
            // language wraps them, the icon stays at the first line); in a
            // window too short for them under the pages, only on Check-up
            Column {
                id: foot
                visible: !Shop.on && y >= sideColumn.y + sideColumn.height + 8
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 12
                spacing: 7
                Rectangle { width: parent.width; height: 1; color: win.t.sideBorder !== undefined ? win.t.sideBorder : Theme.c.divider }
                Row {
                    spacing: 6
                    PathIcon { size: 13; path: DoctorLook.icons.clock; color: win.t.sideMuted; y: 2 }
                    Text {
                        text: Checkup.lastWhen > 0 ? qsTr("Last check-up: %1").arg(Doctor.day(Checkup.lastWhen)) : qsTr("No check-up yet")
                        width: foot.width - 19; wrapMode: Text.Wrap
                        color: win.t.sideMuted
                        font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Row {
                    spacing: 6
                    PathIcon { size: 13; path: DoctorLook.icons.calendar; color: win.t.sideMuted; y: 2 }
                    Text {
                        text: Monthly.on ? qsTr("Monthly check-up: on") : qsTr("Monthly check-up: off")
                        width: foot.width - 19; wrapMode: Text.Wrap
                        color: win.t.sideMuted
                        font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        font.underline: footMouse.containsMouse
                        Accessible.role: Accessible.Link
                        MouseArea { id: footMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Doctor.go("monthly") }
                    }
                }
            }
        }

        // ---- the page ----
        Panel {
            id: content
            x: side.x + side.width + frame.gap; y: side.y
            width: frame.width - x - frame.gap
            height: side.height
            Loader {
                id: pages
                anchors.fill: parent
                focus: true
                source: ({ checkup: "CheckupPage.qml", monthly: "MonthlyPage.qml", speed: "SpeedPage.qml", startup: "StartupPage.qml",
                           space: "SpacePage.qml", copies: "CopiesPage.qml", temps: "TempsPage.qml", log: "LogPage.qml",
                           safety: "SafetyPage.qml", repair: "RepairPage.qml", health: "HealthPage.qml", net: "InternetPage.qml",
                           hardware: "HardwarePage.qml", drivers: "DriversPage.qml", firmware: "FirmwarePage.qml",
                           computer: "ComputerPage.qml" })[win.page] || ""
                onLoaded: item.focus = true
            }
            // While a friend looks: a band at the foot says names are hidden
            Rectangle {
                visible: Doctor.namesHidden
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.margins: 10
                height: 34
                radius: DoctorLook.itemR
                color: DoctorLook.mono ? DoctorLook.paper : DoctorLook.hues.doc.soft
                border.width: 1
                border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.hues.doc.line
                Row {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    PathIcon { size: 15; path: DoctorLook.icons.friend; color: DoctorLook.hues.doc.ink; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("File names are hidden while a friend looks.")
                        color: DoctorLook.hues.doc.ink
                        font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                PushButton {
                    anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                    height: 26; fontSize: 12
                    text: qsTr("Show them again")
                    property string command: "showNames"
                    onClicked: win.run("showNames")
                }
            }
            // What was just done, or why it couldn't be
            Rectangle {
                id: toast
                visible: Doctor.toast !== ""
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom; anchors.bottomMargin: Doctor.namesHidden ? 52 : 16
                width: Math.min(parent.width - 40, toastText.implicitWidth + 32)
                height: toastText.height + 18
                radius: DoctorLook.square ? 0 : 10
                color: DoctorLook.mono ? DoctorLook.ink : Theme.t.popSolid
                border.width: 1
                border.color: DoctorLook.mono ? DoctorLook.ink : Theme.t.popBorder
                Text {
                    id: toastText
                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, toast.parent.width - 72)
                    text: Doctor.toast
                    wrapMode: Text.Wrap
                    color: DoctorLook.mono ? DoctorLook.paper : Theme.t.text
                    font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
                Accessible.role: Accessible.AlertMessage
                Accessible.name: Doctor.toast
            }
        }
        // For every page: Dropdown's menu (menu: menuPopup) and the confirm dialog (confirmDialog.ask(…))
        ContextMenu { id: menuPopup }
        ConfirmDialog { id: confirmDialog }
        // Outline for the rounded looks (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
    }
}
