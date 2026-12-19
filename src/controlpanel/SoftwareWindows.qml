import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint

// Software › Windows apps (the home "Windows apps" picked): a card with
// Windows programs' windows in Ferrix's frames, how many apps there are and
// the space each takes as a small bar chart; then the apps as tiles with their
// own icons, each opening its page (SoftwareWindowsApp.qml). With none yet, a
// picture of how one comes; in a copy of Ferrix without them, that plainly.
Column {
    id: home
    property var page                    // SoftwarePage
    // "top": the card (above Software's filters); "list": the tiles (below them)
    property string part: "top"
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var apps: WindowsApps.apps
    readonly property color hue: page.hueOf("windows")
    readonly property var paint: Paint.hue(page.winHue, t, c)
    readonly property real total: apps.reduce((n, a) => n + Math.max(0, a.size || 0), 0)
    readonly property var bySize: apps.slice().sort((a, b) => (b.size || 0) - (a.size || 0))
    readonly property real biggest: bySize.length ? Math.max(1, bySize[0].size || 0) : 1
    readonly property string line: qsTr("32-bit and 64-bit Windows programs open like any app. Double-click one to add it.")
    spacing: 14

    function kindWords(a) {
        const bits = []
        if (a.kind === "kept") bits.push(qsTr("Kept as it came"))
        if (a.arch === "i386") bits.push(qsTr("32-bit"))
        return bits.join(" · ")
    }

    // ---- not in this copy of Ferrix ----
    PageHero {
        visible: home.part === "top" && WindowsApps.ready && !WindowsApps.available && home.apps.length === 0
        width: parent.width
        hue: home.page.winHue
        padding: 18
        Row {
            width: parent.width
            spacing: 18
            WinFrame {
                width: 120; height: 80
                anchors.verticalCenter: parent.verticalCenter
                title: "setup.exe"; kind: "list"; active: false
                opacity: 0.55
            }
            Column {
                width: parent.width - 138
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Windows apps aren’t included in this copy of Ferrix."); color: home.c.text
                       font.family: home.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Windows programs can’t be added or opened here. Ferrix Store and the Linux boxes have apps for most things.")
                       color: home.c.muted; font.family: home.t.font; font.pixelSize: Theme.fs(12.5) }
            }
        }
    }

    // ---- the apps: windows in Ferrix's frames, how many, and the space each takes ----
    PageHero {
        id: hero
        visible: home.part === "top" && home.apps.length > 0
        width: parent.width
        hue: home.page.winHue
        padding: 16
        Item {
            width: parent.width
            height: Math.max(art.height, facts.implicitHeight)
            // Two of the apps' windows, as they open: in Ferrix's frames
            Item {
                id: art
                width: 232; height: 150
                anchors.verticalCenter: parent.verticalCenter
                readonly property var back: home.bySize[1] || home.bySize[0] || ({})
                readonly property var front: home.bySize[0] || ({})
                function kindOf(a) {
                    const n = (a.name || "").toLowerCase()
                    return a.arch === "i386" ? "game" : n.indexOf("paint") >= 0 ? "paint" : n.indexOf("putty") >= 0 || n.indexOf("terminal") >= 0 ? "terminal"
                         : n.indexOf("zip") >= 0 || n.indexOf("file") >= 0 ? "list" : "text"
                }
                WinFrame {
                    x: 0; y: 4; width: 150; height: 98
                    title: art.back.name || ""; appKey: art.back.id || ""; iconSource: art.back.iconPath || ""
                    kind: art.kindOf(art.back); active: false
                }
                WinFrame {
                    x: 66; y: 38; width: 164; height: 108
                    title: art.front.name || ""; appKey: art.front.id || ""; iconSource: art.front.iconPath || ""
                    kind: art.kindOf(art.front)
                }
                // Its own icon, as it sits in the dock
                WinIcon {
                    x: 6; y: 112; size: 30
                    source: art.front.iconPath || ""; name: art.front.name || ""; key: art.front.id || ""
                }
            }
            Column {
                id: facts
                anchors.left: art.right; anchors.leftMargin: 22
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Row {
                    spacing: 10
                    Text {
                        text: home.apps.length === 1 ? qsTr("1 Windows app") : qsTr("%1 Windows apps").arg(home.apps.length)
                        color: home.c.text; font.family: home.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading; Accessible.name: text
                    }
                    Text {
                        anchors.baseline: parent.children[0].baseline
                        text: qsTr("%1 in their own C: drives").arg(home.page.humanSize(home.total) || "0 B")
                        color: home.c.muted; font.family: home.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                // The space each takes, biggest first
                Column {
                    width: parent.width
                    spacing: 5
                    Repeater {
                        model: home.bySize.slice(0, 6)
                        delegate: Item {
                            id: bar
                            required property var modelData
                            width: parent.width; height: 18
                            WinIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; source: bar.modelData.iconPath || ""; name: bar.modelData.name; key: bar.modelData.id }
                            Text {
                                id: barName
                                x: 24; width: 112; anchors.verticalCenter: parent.verticalCenter
                                elide: Text.ElideRight; text: bar.modelData.name
                                color: home.c.text; font.family: home.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Rectangle {
                                id: track
                                x: 142; width: parent.width - x - 64; height: 7
                                anchors.verticalCenter: parent.verticalCenter
                                radius: home.c.square ? 0 : 3.5
                                color: home.c.mono ? home.c.bg : Paint.alpha(home.c.text, 0.07)
                                border.width: home.c.mono ? 1 : 0; border.color: home.c.text
                                Rectangle {
                                    width: Math.max(4, parent.width * Math.min(1, (bar.modelData.size || 0) / home.biggest)); height: parent.height
                                    radius: parent.radius
                                    color: home.c.mono ? home.c.text : home.hue
                                    opacity: home.c.mono ? 1 : 0.55 + 0.45 * Math.min(1, (bar.modelData.size || 0) / home.biggest)
                                }
                            }
                            Text {
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                width: 58; horizontalAlignment: Text.AlignRight
                                text: bar.modelData.sizeText || "—"
                                color: home.c.text; font.family: home.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Accessible.role: Accessible.StaticText
                            Accessible.name: bar.modelData.name + ", " + (bar.modelData.sizeText || "")
                        }
                    }
                }
            }
        }
        Row {
            y: Math.max(art.height, facts.implicitHeight) + 12
            width: parent.width
            spacing: 8
            PathIcon { y: 1; size: 15; color: home.c.mono ? home.c.text : home.hue; path: "M4 5h16v14H4z M4 9h16 M12 9v10 M4 14h16" }
            Text { width: parent.width - 23; wrapMode: Text.Wrap; text: home.line; color: home.c.text; font.family: home.t.font; font.pixelSize: Theme.fs(12.5) }
        }
    }

    // ---- none yet: how one comes ----
    PageHero {
        visible: home.part === "top" && WindowsApps.available && home.apps.length === 0
        width: parent.width
        hue: home.page.winHue
        padding: 20
        Column {
            width: parent.width
            spacing: 12
            // A setup file, double-clicked, opens as an app in Ferrix's frame
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 330; height: 112
                Item {
                    id: exeFile
                    x: 6; y: 18
                    width: 62; height: 76
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: home.c.mono ? "#000000" : home.paint.line; strokeWidth: 1.5
                            fillColor: home.c.mono ? "#FFFFFF" : home.c.card
                            joinStyle: ShapePath.RoundJoin
                            PathSvg { path: "M2 2 H44 L60 18 V74 H2 Z" }
                        }
                        ShapePath {
                            strokeColor: home.c.mono ? "#000000" : home.paint.line; strokeWidth: 1.5; fillColor: "transparent"
                            PathSvg { path: "M44 2 V18 H60" }
                        }
                    }
                    // Four panes: a program
                    Grid {
                        x: 18; y: 26; columns: 2; spacing: 2
                        Repeater { model: 4; Rectangle { width: 11; height: 11; radius: home.c.square ? 0 : 1.5; color: home.c.mono ? "#000000" : home.hue; opacity: home.c.mono ? 1 : 0.85 } }
                    }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; y: 56; text: ".exe"; color: home.c.muted; font.family: home.t.font; font.pixelSize: 12; font.weight: Font.DemiBold }
                }
                // Double-click
                Item {
                    x: 78; y: 34; width: 60; height: 40
                    Repeater {
                        model: 2
                        Rectangle {
                            required property int index
                            x: 6 + index * 9; y: 6 + index * 3
                            width: 16; height: 16; radius: 8
                            color: "transparent"; border.width: 1.5; border.color: home.c.mono ? "#000000" : home.hue
                            opacity: index === 0 ? 1 : 0.45
                        }
                    }
                    Shape {
                        x: 30; y: 13
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath { strokeColor: home.c.mono ? "#000000" : home.c.muted; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                                    PathSvg { path: "M0 8 H22 M16 2 L22 8 L16 14" } }
                    }
                }
                WinFrame {
                    x: 150; y: 6; width: 176; height: 100
                    title: qsTr("Your program"); kind: "text"
                }
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: qsTr("No Windows apps yet")
                color: home.c.text; font.family: home.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: home.line
                color: home.c.muted; font.family: home.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }

    // ---- the apps, each with its own icon ----
    Flow {
        id: grid
        visible: home.part === "list" && home.apps.length > 0
        width: parent.width
        spacing: 12
        readonly property int columns: width > 900 ? 4 : 3
        readonly property real tileW: Math.floor((width - (columns - 1) * spacing) / columns)
        Repeater {
            model: home.apps
            delegate: Rectangle {
                id: tile
                required property var modelData
                readonly property var a: modelData
                readonly property bool busy: WindowsApps.busyId === a.id
                width: grid.tileW
                height: 168
                radius: home.c.radius + 2
                color: home.c.card
                border.width: tileMouse.containsMouse && home.c.mono ? 2 : 1
                border.color: tileMouse.containsMouse && !home.c.mono ? Paint.alpha(home.hue, 0.55) : home.c.cardBorder
                Rectangle {
                    anchors.fill: parent; radius: parent.radius
                    visible: tileMouse.containsMouse && !home.c.mono
                    color: Paint.alpha(home.hue, Paint.isDark(home.c) ? 0.1 : 0.05)
                }
                MouseArea {
                    id: tileMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: home.page.openWindowsApp(tile.a.id)
                }
                Column {
                    x: 14; y: 16
                    width: parent.width - 28
                    spacing: 6
                    WinIcon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        size: 52
                        source: tile.a.iconPath || ""; name: tile.a.name; key: tile.a.id
                        opacity: tile.busy ? 0.4 : 1
                        // Open now
                        Rectangle {
                            visible: tile.a.running === true
                            x: parent.width - 9; y: parent.height - 9
                            width: 12; height: 12; radius: home.c.square ? 0 : 6
                            color: home.c.mono ? "#000000" : home.c.ok
                            border.width: 2; border.color: home.c.mono ? "#FFFFFF" : (Paint.isDark(home.c) ? "#1F2937" : "#FFFFFF")
                        }
                    }
                    Text {
                        width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                        text: tile.a.name
                        color: home.c.text; font.family: home.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                        text: [tile.a.publisher, tile.a.version].filter((x) => !!x).join(" · ")
                        color: home.c.muted; font.family: home.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Text {
                        width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                        visible: text !== ""
                        text: tile.busy ? (WindowsApps.busyWhat === "remove" ? qsTr("Removing…") : qsTr("Resetting…")) : home.kindWords(tile.a)
                        color: tile.busy ? home.c.text : home.c.muted; font.family: home.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                // Its size and when it was added; whether it's open
                Item {
                    x: 14; width: parent.width - 28; height: 34
                    anchors.bottom: parent.bottom
                    Rectangle { width: parent.width; height: 1; color: home.c.divider }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 1
                        text: [tile.a.sizeText, tile.a.addedText ? qsTr("added %1").arg(tile.a.addedText) : ""].filter((x) => !!x).join(" · ")
                        color: home.c.muted; font.family: home.t.font; font.pixelSize: Theme.fs(11)
                    }
                    Text {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 1
                        text: tile.a.running ? qsTr("Open now") : "›"
                        color: tile.a.running ? home.c.ok : home.c.muted
                        font.family: home.t.font; font.pixelSize: Theme.fs(tile.a.running ? 11.5 : 16); font.weight: Font.DemiBold
                    }
                }
                Accessible.role: Accessible.Button
                Accessible.name: tile.a.name + (tile.a.running ? ", " + qsTr("open now") : "")
            }
        }
    }
}
