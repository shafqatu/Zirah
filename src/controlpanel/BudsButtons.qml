import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Your earbuds › Buttons (Touch, on those without a stem): where to press,
// what each press does, and what holding does, one bud at a time. The presses
// are the earbuds' own; holding, what it goes through and the times are yours.
Column {
    id: part
    property var page
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var can: page ? page.can : ({})
    readonly property var now: page ? page.now : ({})
    readonly property bool ready: page ? page.ready : false
    readonly property bool apple: page ? page.apple : false
    readonly property var pr: page ? page.pr : ({})
    readonly property bool stem: pr.shape === "stem"
    readonly property var art: EarbudArt.icons
    readonly property color hot: c.mono ? c.text : "#F59E0B"
    width: parent ? parent.width : 0
    spacing: 10

    component Words: Text { color: part.c.text; font.family: part.t.font; font.pixelSize: Theme.fs(12.5); wrapMode: Text.Wrap }
    component Small: Text { color: part.c.muted; font.family: part.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }

    readonly property var presses: {
        const l = part.can.headset ? [[1, qsTr("Press the crown once"), qsTr("Play or pause")], [2, qsTr("Press it twice"), qsTr("Next song")], [3, qsTr("Press it three times"), qsTr("Song before")], [0, qsTr("Turn the crown"), qsTr("Louder or quieter")]]
            : part.stem ? [[1, qsTr("Press once"), qsTr("Play or pause")], [2, qsTr("Press twice"), qsTr("Next song")], [3, qsTr("Press three times"), qsTr("Song before")]]
            : [[1, qsTr("Tap once"), qsTr("Play or pause")], [2, qsTr("Tap twice"), qsTr("Next song")], [3, qsTr("Tap three times"), qsTr("Song before")]]
        if (part.can.swipe) l.push([0, qsTr("Swipe up or down"), qsTr("Louder or quieter")])
        return l
    }

    Item {
        width: parent.width
        height: wide ? Math.max(pictureCard.implicitHeight, right.implicitHeight) : right.y + right.implicitHeight
        readonly property bool wide: width >= 560
        Rectangle {
            id: pictureCard
            width: parent.wide ? 250 : parent.width
            height: parent.wide ? parent.height : implicitHeight
            implicitHeight: 248
            radius: part.c.radius; color: part.c.card; border.width: 1; border.color: part.c.cardBorder
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("The place to press, in colour on each one")
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                y: (parent.height - 40 - height) / 2
                spacing: 4
                Repeater {
                    model: part.can.headset ? [""] : [qsTr("Left"), qsTr("Right")]
                    delegate: Column {
                        id: one
                        required property string modelData
                        required property int index
                        spacing: 6
                        Earbud { tall: 147; shape: part.pr.shape || "stem"; mirrored: one.index === 0 && !part.can.headset; hot: part.hot; night: Paint.isDark(part.c) }
                        Small { visible: one.modelData !== ""; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: one.modelData; font.weight: Font.DemiBold; font.pixelSize: Theme.fs(12) }
                    }
                }
            }
            Small {
                anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                x: 12; width: parent.width - 24; horizontalAlignment: Text.AlignHCenter
                text: part.can.headset ? qsTr("The crown and the button are on the right one") : part.stem ? qsTr("Press the flat part of a stem") : qsTr("Tap the middle of one")
            }
        }
        Column {
            id: right
            x: parent.wide ? 262 : 0
            y: parent.wide ? 0 : pictureCard.implicitHeight + 10
            width: parent.width - x
            spacing: 10
            Card {
                width: parent.width
                padding: 4
                Repeater {
                    model: part.presses
                    delegate: Item {
                        id: press
                        required property var modelData
                        required property int index
                        x: 10; width: parent.width - 20; height: Math.max(34, pHow.implicitHeight + 10, pDoes.implicitHeight + 10)
                        Rectangle { visible: press.index > 0; width: parent.width; height: 1; color: part.c.divider }
                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4
                            Repeater {
                                model: press.modelData[0] || 1
                                delegate: Rectangle { width: press.modelData[0] ? 9 : 40; height: 9; radius: part.c.square ? 0 : 4.5; color: part.hot }
                            }
                        }
                        Words { id: pHow; x: 60; width: Math.min(160, (parent.width - 60) * 0.45); anchors.verticalCenter: parent.verticalCenter; text: press.modelData[1]; font.weight: Font.DemiBold }
                        Words { id: pDoes; x: pHow.x + pHow.width + 12; width: parent.width - x - (swipeSwitch.visible ? 46 : 0); anchors.verticalCenter: parent.verticalCenter; text: press.modelData[2] }
                        Toggle {
                            id: swipeSwitch
                            visible: press.modelData[0] === 0 && part.can.swipe === true
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            name: qsTr("Swipe to turn the volume"); enabled: part.ready; checked: part.now.swipe === 1
                            onToggled: (on) => part.page.set("swipe", on)
                        }
                    }
                }
            }
            BudsGrid {
                id: holds
                visible: part.can.hold === true && !part.can.headset
                width: parent.width
                across: 2; narrow: 300
                Repeater {
                    model: [{ key: "holdLeft", label: qsTr("Hold the left one") }, { key: "holdRight", label: qsTr("Hold the right one") }]
                    delegate: Rectangle {
                        id: hold
                        required property var modelData
                        readonly property var choices: {
                            const l = [{ id: 0, label: qsTr("Noise control"), d: part.art.sliders }]
                            if (part.can.ask) l.push({ id: 1, label: qsTr("Ask Professor"), d: part.art.star })
                            if (part.can.holdVolume) l.push({ id: 2, label: hold.modelData.key === "holdLeft" ? qsTr("Quieter") : qsTr("Louder"), d: part.art.volume })
                            return l
                        }
                        width: holds.cell; height: holds.tall
                        implicitHeight: holdCol.implicitHeight + 22
                        radius: part.c.radius; color: part.c.card; border.width: 1; border.color: part.c.cardBorder
                        Column {
                            id: holdCol
                            x: 12; y: 10; width: parent.width - 24
                            spacing: 8
                            Small { width: parent.width; text: hold.modelData.label; font.weight: Font.DemiBold; font.pixelSize: Theme.fs(12) }
                            Row {
                                id: picks
                                width: parent.width
                                spacing: 6
                                Accessible.role: Accessible.Grouping
                                Accessible.name: hold.modelData.label
                                Repeater {
                                    model: hold.choices
                                    delegate: BudsTile {
                                        id: pick
                                        required property var modelData
                                        width: Math.floor((picks.width - (hold.choices.length - 1) * 6) / hold.choices.length); height: 58
                                        on: part.ready && part.now[hold.modelData.key] === modelData.id
                                        enabled: part.ready
                                        pickable: hold.choices.length > 1
                                        name: modelData.label
                                        onPicked: part.page.set(hold.modelData.key, modelData.id)
                                        readonly property color ink: part.c.mono ? part.c.text : on ? pick.accentInk : part.c.muted
                                        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; y: 9; size: 18; lineWidth: 2; color: pick.ink; path: pick.modelData.d }
                                        Text {
                                            x: 3; y: 33; width: parent.width - 6; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                                            text: pick.modelData.label; color: pick.ink; font.family: part.t.font; font.pixelSize: Theme.fs(11.5); font.weight: pick.on ? Font.DemiBold : Font.Medium
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    component Box: Rectangle {
        id: bx
        property string title
        default property alias content: bxCol.data
        implicitHeight: bxCol.implicitHeight + 22
        radius: part.c.radius; color: part.c.card; border.width: 1; border.color: part.c.cardBorder
        Column {
            id: bxCol
            x: 12; y: 10; width: parent.width - 24
            spacing: 8
            Words { width: parent.width; text: bx.title; font.weight: Font.DemiBold }
        }
    }
    BudsGrid {
        id: more
        width: parent.width
        across: Math.max(1, (cycleBox.visible ? 1 : 0) + (pressBox.visible ? 1 : 0) + (holdBox.visible ? 1 : 0) + (touchBox.visible ? 1 : 0))
        Box {
            id: cycleBox
            visible: part.can.cycle === true
            width: more.cell; height: more.tall
            title: part.can.headset ? qsTr("The button goes through") : qsTr("Holding goes through")
            // Two of them at least; the ones that take exactly two let the first go
            function flip(bit) {
                const was = Math.max(0, part.now.cycle)
                let v = was ^ bit
                const n = [1, 2, 4, 8].filter((b) => v & b)
                if (part.can.cyclePair && n.length > 2) v = bit | n.filter((b) => b !== bit)[n.length - 2]
                if ([1, 2, 4, 8].filter((b) => v & b).length >= 2) part.page.set("cycle", v)
            }
            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    model: {
                        const l = []
                        if (part.can.cancel) l.push({ bit: 2, label: qsTr("Noise Cancellation") })
                        if (part.can.adaptive) l.push({ bit: 8, label: qsTr("Adaptive") })
                        if (part.can.open) l.push({ bit: 4, label: part.apple ? qsTr("Transparency") : qsTr("Ambient sound") })
                        l.push({ bit: 1, label: qsTr("Off") })
                        return l
                    }
                    delegate: Rectangle {
                        id: chip
                        required property var modelData
                        readonly property bool on: part.ready && part.now.cycle > 0 && (part.now.cycle & modelData.bit) !== 0
                        width: chipText.implicitWidth + 18; height: 24
                        radius: part.c.square ? 0 : 12
                        opacity: part.ready ? 1 : 0.5
                        color: on ? (part.c.mono ? part.c.text : Paint.alpha(part.c.accent, Paint.isDark(part.c) ? 0.2 : 0.12)) : chipMouse.containsMouse ? part.c.hover : "transparent"
                        border.width: on && !part.c.mono ? 0 : 1; border.color: part.c.mono ? part.c.text : part.c.cardBorder
                        activeFocusOnTab: true
                        Accessible.role: Accessible.CheckBox; Accessible.name: modelData.label; Accessible.checked: on
                        Keys.onSpacePressed: if (part.ready) cycleBox.flip(modelData.bit)
                        Rectangle { visible: chip.activeFocus; anchors.fill: parent; anchors.margins: -2; radius: parent.radius + 2; color: "transparent"; border.width: 2; border.color: part.c.accent }
                        Text {
                            id: chipText
                            anchors.centerIn: parent; text: chip.modelData.label
                            color: chip.on ? (part.c.mono ? part.c.bg : part.t.style === "unix" && !part.t.dark ? "#26335F" : part.c.accent) : part.c.muted
                            font.family: part.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                        }
                        MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; enabled: part.ready; onClicked: cycleBox.flip(chip.modelData.bit) }
                    }
                }
            }
        }
        Box {
            id: pressBox
            visible: part.can.speeds === true
            width: more.cell; height: more.tall
            title: qsTr("Time between presses")
            Segmented {
                fontSize: 11.5; enabled: part.ready
                options: [{ value: 0, label: qsTr("Normal") }, { value: 1, label: qsTr("Longer") }, { value: 2, label: qsTr("Longest") }]
                current: part.now.press
                onPicked: (v) => part.page.set("press", v)
            }
        }
        Box {
            id: holdBox
            visible: part.can.speeds === true
            width: more.cell; height: more.tall
            title: qsTr("How long to hold")
            Segmented {
                fontSize: 11.5; enabled: part.ready
                options: [{ value: 0, label: qsTr("Normal") }, { value: 1, label: qsTr("Longer") }, { value: 2, label: qsTr("Longest") }]
                current: part.now.holdTime
                onPicked: (v) => part.page.set("holdTime", v)
            }
        }
        Box {
            id: touchBox
            visible: part.can.touchLock === true
            width: more.cell; height: more.tall
            title: part.stem ? qsTr("Presses do something") : qsTr("Touches do something")
            Item {
                width: parent.width; height: Math.max(24, touchWords.implicitHeight)
                Small { id: touchWords; width: parent.width - 50; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Off: you can put them right without stopping the music.") }
                Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: touchBox.title; enabled: part.ready; checked: part.now.touch !== 0
                         onToggled: (on) => part.page.set("touch", on) }
            }
        }
    }
}
