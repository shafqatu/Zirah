import QtQuick
import Zirah.Ui
import Zirah.Help
import "help/Pages.js" as Pages

// One question: its steps (each shows its place in the picture), a thing worth
// knowing, "Show me on my screen", and two pages to see too.
Item {
    id: view
    property var host
    property var page: null
    property int step: 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool wide: width > 740
    readonly property bool canShow: page !== null && Pages.shown(page).length > 0
    // The place in the picture: this step's, else the one before it, else the first there is
    readonly property var at: {
        const s = page ? page.steps : []
        for (let i = step; i >= 0; --i) if (s[i] && s[i].at) return s[i].at
        const next = s.find(x => x.at)
        return next ? next.at : null
    }
    onPageChanged: { step = 0; flick.contentY = 0 }
    focus: true
    Component.onCompleted: forceActiveFocus()
    Keys.onPressed: (e) => {
        const n = e.key - Qt.Key_1
        if (n >= 0 && page && n < page.steps.length) { step = n; e.accepted = true }
    }

    HelpBar { id: bar; width: parent.width; host: view.host }

    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: foot.top }
        contentWidth: width
        contentHeight: Math.max(title.y + title.height + 16 + (view.wide ? Math.max(stepsBox.height, pic.height) : stepsBox.height + pic.height + 16), 0) + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Text {
            id: title
            x: 26; y: 22
            width: parent.width - 52; wrapMode: Text.Wrap
            text: view.page ? view.page.q : ""
            color: view.c.text
            font.family: view.t.font; font.pixelSize: Theme.fs(25); font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Picture {
            id: pic
            x: view.wide ? parent.width - width - 26 : 26
            y: title.y + title.height + 16
            width: view.wide ? Math.round((parent.width - 52) * 0.55) : parent.width - 52
            height: Math.min(Math.round(width * 0.68), view.wide ? 420 : 300)
            at: view.at
        }
        Column {
            id: stepsBox          // (not "left": that is an anchor inside the rows)
            x: 18
            y: view.wide ? pic.y : pic.y + pic.height + 14
            width: view.wide ? pic.x - x - 24 : parent.width - 36
            spacing: 6
            Repeater {
                model: view.page ? view.page.steps : []
                delegate: Rectangle {
                    id: one
                    required property var modelData
                    required property int index
                    readonly property bool on: index === view.step
                    width: stepsBox.width
                    height: Math.max(56, words.implicitHeight + 22)
                    radius: view.c.itemRadius + (view.c.square ? 0 : 3)
                    color: press.pressed ? view.t.press : on || press.containsMouse ? view.c.hover : "transparent"
                    border.width: activeFocus ? 2 : 0
                    border.color: view.c.accent
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Step %1. %2").arg(index + 1).arg(modelData.t)
                    Accessible.onPressAction: view.step = index
                    Keys.onReturnPressed: view.step = index
                    Keys.onSpacePressed: view.step = index
                    Rectangle {
                        id: dot
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: 30; height: 30; radius: view.c.square ? 0 : 15
                        color: one.on ? view.c.accent : "transparent"
                        border.width: 1.5
                        border.color: one.on ? view.c.accent : view.c.muted
                        Text { anchors.centerIn: parent; text: one.index + 1; color: one.on ? (view.c.mono ? view.t.cSolid : view.t.onAccent) : view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
                    }
                    Text {
                        id: words
                        x: 52; width: parent.width - x - 10
                        anchors.verticalCenter: parent.verticalCenter
                        wrapMode: Text.Wrap
                        text: one.modelData.t
                        color: view.c.text
                        font.family: view.t.font; font.pixelSize: Theme.fs(15.5); font.weight: Font.Medium
                    }
                    MouseArea { id: press; anchors.fill: parent; hoverEnabled: true; onClicked: view.step = one.index }
                    // Its key (1 to 9), beside the row: under it, it covered the next step
                    HoverTip { target: one; tipBeside: true; hovered: press.containsMouse && one.index < 9; command: "step." + (one.index + 1) }
                }
            }
            Text {
                visible: text !== ""
                x: 10; width: parent.width - 20
                topPadding: 8; bottomPadding: 10
                wrapMode: Text.Wrap
                // With problem reports on, the crash page's "Nothing is sent by itself" isn't the whole story
                text: !view.page ? "" : view.page.id === "went-wrong" && Help.reports
                      ? qsTr("A report goes only when you say yes, or by itself if you chose that in Control Panel › Privacy. Were the bar and dock gone for a moment? The desktop restarted; your apps stayed open.")
                      : view.page.note || ""
                color: view.c.muted
                lineHeight: 1.2
                font.family: view.t.font; font.pixelSize: Theme.fs(14.5)
            }
            PushButton {
                x: 10; height: 38; fontSize: 14; padding: 18
                visible: view.canShow
                primary: true
                text: qsTr("Show me on my screen")
                property string command: "showMe"
                onClicked: view.host.run("showMe")
            }
            // The board ReportsAround: "Something went wrong › Report it"
            PushButton {
                x: 10; height: 38; fontSize: 14; padding: 18
                visible: view.page !== null && view.page.id === "went-wrong" && Help.reports
                text: qsTr("Report it")
                onClicked: Help.reportProblem()
            }
        }
    }
    ScrollBar { anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: flick.bottom; flickable: flick }

    component Link: Text {
        id: link
        signal clicked()
        color: view.c.text
        font.family: view.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold; font.underline: true
        verticalAlignment: Text.AlignVCenter
        height: 36
        activeFocusOnTab: true
        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: clicked()
        Keys.onReturnPressed: clicked()
        Keys.onSpacePressed: clicked()
        Rectangle { visible: link.activeFocus; anchors.fill: parent; anchors.margins: -3; color: "transparent"; border.width: 2; border.color: view.c.accent; radius: view.c.itemRadius }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: link.clicked() }
    }
    Item {
        id: foot
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: links.height + 22
        Rectangle { x: 26; width: parent.width - 52; height: 1; color: view.c.divider }
        Flow {
            id: links
            x: 26; y: 12
            width: parent.width - 52
            spacing: 18
            Text { visible: more.count > 0; text: qsTr("See also"); height: 36; verticalAlignment: Text.AlignVCenter; color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(14.5) }
            Repeater {
                id: more
                model: view.page ? (view.page.also || []).map(Pages.byId).filter(Boolean) : []
                delegate: Link { required property var modelData; text: modelData.q; onClicked: view.host.openPage(modelData.id) }
            }
            Row {
                spacing: 8
                Image {
                    visible: view.host.him
                    width: 32; height: 32; anchors.verticalCenter: parent.verticalCenter
                    source: "file:///usr/share/zirah/professor/face-" + (view.t.style === "mono" ? "pen" : "ink") + ".webp"
                    sourceSize: Qt.size(96, 96); smooth: true; mipmap: true
                }
                Link { text: qsTr("Something else? Ask Professor"); onClicked: view.host.ask("") }
            }
        }
    }
}
