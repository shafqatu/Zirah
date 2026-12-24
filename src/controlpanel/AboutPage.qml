import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › About: Zirah, this computer, and the licences. At the top,
// the Zirah mark large with this version, and this computer drawn with its
// processor, memory and disk as small meters; under it, the computer's
// name and parts, and what Zirah is built from.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var about: ControlPanel.about
    readonly property color hueColor: "#64748B"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var f: Hardware.facts || ({})
    readonly property real memFrac: f.memTotal > 0 ? Math.min(1, f.memUsed / f.memTotal) : 0
    readonly property real diskFrac: about.diskTotal > 0 ? Math.min(1, 1 - about.diskFree / about.diskTotal) : 0

    component Glyph: Shape {
        property string d
        property color ink
        property real px: 18
        property real stroke: 2
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: stroke; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }
    // A processor's name as people say it, for the drawn computer's small screen:
    // "Intel(R) Core(TM) i7-9750H CPU @ 2.60GHz" is "Intel Core i7-9750H",
    // "AMD Ryzen 7 5800X 8-Core Processor" is "AMD Ryzen 7 5800X". The list
    // under it keeps the whole name.
    function cpuName(n) {
        return (n || "").replace(/\((R|TM)\)|®|™/gi, "")
            .replace(/\s*@\s*[\d.]+\s*[GM]Hz/i, "")
            .replace(/\s+(w\/|with)\s+Radeon.*$/i, "")
            .replace(/\s+\d+-Core(\s+Processor)?$/i, "")
            .replace(/\s+(CPU|Processor)(?=\s|$)/gi, "")
            .replace(/\s+/g, " ").trim()
    }
    // A meter on the drawn screen: what, how much, and a bar
    component Meter: Item {
        id: meter
        property string d
        property string label
        property string value
        property real frac: 0
        property bool bar: true
        width: parent ? parent.width : 0; height: 34
        Glyph { y: 2; px: 15; d: meter.d; ink: hero.d.text }
        // The label takes what the value leaves, and is shortened with … past that
        // (a long processor name ran under "6 cores" and off the screen, 25 Dec 2026)
        Text {
            x: 22; y: 0
            width: Math.max(0, meter.width - 22 - meterValue.implicitWidth - 8)
            elide: Text.ElideRight
            text: meter.label; color: hero.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
        }
        Text { id: meterValue; anchors.right: parent.right; y: 0; text: meter.value; color: hero.text; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
        Rectangle {
            visible: meter.bar
            x: 22; y: 20
            width: parent.width - 22; height: 6; radius: page.c.square ? 0 : 3
            color: hero.d.track
            border.width: page.c.mono ? 1 : 0; border.color: hero.text
            Rectangle { width: Math.max(page.c.square ? 0 : 6, parent.width * meter.frac); height: parent.height; radius: parent.radius; color: page.c.mono ? hero.text : "#93C5FD" }
        }
        Accessible.role: Accessible.ProgressBar
        Accessible.name: meter.label + ": " + meter.value
    }

    // ---- Zirah, and this computer ------------------------------------------------------
    PageHero {
        id: hero
        width: parent.width
        hue: page.hueColor
        deep: true
        padding: 22
        Item {
            id: aboutHero
            readonly property bool narrow: width < 620
            width: parent.width
            height: narrow ? brand.implicitHeight + 20 + computer.height : Math.max(brand.implicitHeight, computer.height)
            // Rings, for depth
            Rectangle { visible: !page.c.mono; x: -90; y: -120; width: 280; height: 280; radius: 140; color: "transparent"; border.width: 24; border.color: hero.d.soft }
            Rectangle { visible: !page.c.mono; x: parent.width * 0.42; y: 70; width: 180; height: 180; radius: 90; color: "transparent"; border.width: 14; border.color: hero.d.soft }

            Row {
                id: brand
                width: aboutHero.narrow ? parent.width : parent.width - computer.width - 20
                y: aboutHero.narrow ? 0 : (parent.height - height) / 2
                spacing: 18
                Item {
                    width: 96; height: 96
                    anchors.verticalCenter: parent.verticalCenter
                    Image {
                        id: metalMark
                        anchors.fill: parent
                        visible: !page.c.mono && status === Image.Ready
                        source: page.c.mono ? "" : "file:///usr/share/zirah/zirah-mark-metal.svg"
                        sourceSize: Qt.size(192, 192)
                        smooth: true
                    }
                    Mark {
                        visible: !metalMark.visible
                        anchors.fill: parent
                        size: 96
                        ink: hero.text
                        accent: page.c.mono ? hero.text : "#93C5FD"
                    }
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("The Zirah mark")
                }
                Column {
                    width: parent.width - 96 - 18
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    Text { width: parent.width; wrapMode: Text.Wrap; text: page.about.os || "Zirah"; color: hero.text; font.family: page.t.brandFont; font.pixelSize: Theme.fs(26); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: [page.about.version ? qsTr("Version %1").arg(page.about.version) : "", UpdatesInfo.built ? qsTr("built %1").arg(UpdatesInfo.built) : "", qsTr("from Debian 13")].filter((x) => x).join(" · ")
                        color: hero.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Linux %1 · %2").arg(page.about.kernel).arg(page.about.architecture); color: hero.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                    Flow {
                        width: parent.width; topPadding: 8
                        spacing: 6
                        Repeater {
                            model: [qsTr("Free and open source"), qsTr("Sends nothing about you"), qsTr("Its own desktop")]
                            delegate: Rectangle {
                                required property string modelData
                                width: chipText.implicitWidth + 18; height: 22; radius: page.c.square ? 0 : 11
                                color: hero.d.chip; border.width: 1; border.color: hero.d.chipBorder
                                Text { id: chipText; anchors.centerIn: parent; text: modelData; color: hero.text; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                }
            }

            // This computer, drawn: its screen shows the processor, memory and disk
            Item {
                id: computer
                x: parent.width - width
                y: aboutHero.narrow ? brand.height + 20 : (parent.height - height) / 2
                width: 270; height: 180
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("This computer")
                Rectangle {
                    id: screen
                    width: parent.width; height: 146
                    radius: page.c.square ? 0 : 10
                    color: page.c.mono ? page.c.text : Paint.alpha("#000000", 0.28)
                    border.width: 1.5; border.color: hero.d.chipBorder
                    Column {
                        x: 16; y: 12
                        width: parent.width - 32
                        spacing: 6
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: page.about.hostName
                            color: hero.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                        Meter {
                            d: "M8 8h8v8H8z M5 5h14v14H5z M9 2v3 M15 2v3 M9 19v3 M15 19v3 M2 9h3 M2 15h3 M19 9h3 M19 15h3"
                            label: page.cpuName(page.f.cpuModel) || qsTr("Processor")
                            value: page.f.cores ? (page.f.cores === 1 ? qsTr("1 core") : qsTr("%1 cores").arg(page.f.cores)) : ""
                            bar: false
                            height: 30
                            // A square for each core
                            Row {
                                x: 22; y: 18
                                spacing: 3
                                Repeater {
                                    model: Math.min(32, page.f.cores || 0)
                                    delegate: Rectangle { width: 8; height: 8; radius: page.c.square ? 0 : 2; color: page.c.mono ? hero.text : "#93C5FD" }
                                }
                            }
                        }
                        Meter {
                            d: "M3 8h18v8H3z M7 8v8 M11 8v8 M15 8v8 M6 16v3 M18 16v3"
                            label: qsTr("Memory")
                            value: page.f.memTotal ? qsTr("%1 of %2").arg(page.f.memUsedText || "").arg(page.f.memTotalText || "") : ""
                            frac: page.memFrac
                        }
                        Meter {
                            d: "M5 5h14l2 7v6H3v-6z M3 12h18 M7 15.5h.01"
                            label: qsTr("Disk")
                            value: page.about.diskText ? qsTr("%1 free of %2").arg(page.about.diskFreeText).arg(page.about.diskText) : ""
                            frac: page.diskFrac
                        }
                    }
                }
                // The stand
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: screen.height; width: 26; height: 22; color: hero.d.chip; border.width: page.c.mono ? 1 : 0; border.color: hero.text }
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: screen.height + 20; width: 96; height: 6; radius: page.c.square ? 0 : 3; color: hero.d.chipBorder }
            }
        }
    }

    // ---- This computer ------------------------------------------------------------------
    Card {
        width: parent.width
        Item {
            width: parent.width; height: 50
            Rectangle {
                id: compIcon
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 30; height: 30; radius: page.c.square ? 0 : 8
                color: page.c.mono ? page.c.bg : page.hue.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                Glyph { anchors.centerIn: parent; px: 17; d: "M3 4h18v12H3z M8 20h8 M12 16v4"; ink: page.hue.ink }
            }
            Text {
                anchors.left: compIcon.right; anchors.leftMargin: 11; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("This computer"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
        }
        SettingRow { title: qsTr("Computer name"); Text { text: page.about.hostName; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium } }
        Repeater {
            model: Hardware.summary
            delegate: SettingRow {
                required property var modelData
                title: modelData.label
                Text { text: modelData.value + (modelData.sub ? " · " + modelData.sub : ""); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13) }
            }
        }
        SettingRow {
            title: qsTr("Every part, and its driver")
            divider: false
            PushButton { text: qsTr("Hardware…"); onClicked: page.host.open("hardware") }
        }
    }

    // ---- What Zirah is built from --------------------------------------------------------
    Card {
        width: parent.width
        Item {
            width: parent.width; height: 50
            Rectangle {
                id: swIcon
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 30; height: 30; radius: page.c.square ? 0 : 8
                color: page.c.mono ? page.c.bg : page.hue.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                Glyph { anchors.centerIn: parent; px: 17; d: "M12 3l8 4.5v9L12 21l-8-4.5v-9z M12 12l8-4.5 M12 12v9 M12 12L4 7.5"; ink: page.hue.ink }
            }
            Text {
                anchors.left: swIcon.right; anchors.leftMargin: 11; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Built from"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
        }
        Grid {
            id: parts
            x: 16; width: parent.width - 32
            topPadding: 12; bottomPadding: 12
            columns: 4
            columnSpacing: 10
            Repeater {
                model: [{ label: qsTr("Debian"), value: "13" }, { label: qsTr("Linux"), value: page.about.kernel.split("+")[0].split("-")[0] },
                        { label: qsTr("Qt"), value: page.about.qt }, { label: qsTr("Windows by"), value: "Wayfire" }]
                delegate: Rectangle {
                    required property var modelData
                    width: (parts.width - 30) / 4; height: 54
                    radius: page.c.itemRadius
                    color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.03)
                    border.width: 1; border.color: page.c.mono ? page.c.text : page.c.divider
                    Column {
                        anchors.centerIn: parent
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.value; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    }
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: page.c.divider }
        SettingRow {
            title: qsTr("Open-source licences")
            subtitle: qsTr("Zirah is built from free and open-source software. Each package's licence is in its folder under /usr/share/doc.")
            divider: false
            PushButton {
                visible: page.about.licences !== ""
                text: qsTr("Show licences")
                onClicked: ControlPanel.openFolder(page.about.licences)
            }
        }
    }
}
