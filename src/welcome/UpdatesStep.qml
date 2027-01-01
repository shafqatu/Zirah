import QtQuick
import Zirah.Ui
import Zirah.Welcome

// How should updates come? (0.9.6, the board "UpdatesChoice", picture 4):
// the same three ways as Control Panel › Updates & Recovery, By themselves
// picked. Welcome's finish hands the choice to Zirah's update service
// (zirah-welcome-helper: updates=auto|ask|manual, SetMode); Control Panel
// changes it later.
Item {
    id: page
    property var host
    readonly property var k: Look.k
    readonly property var h: host || ({})

    readonly property var ways: [
        { value: "auto", label: qsTr("By themselves"), tag: qsTr("Recommended"),
          line: qsTr("Downloaded quietly. A restart puts them in. Security fixes come soonest."),
          d: "M12 3v10 M8 9l4 4 4-4 M4 15v5h16v-5" },
        { value: "ask", label: qsTr("Ask me first"), tag: "",
          line: qsTr("Zirah looks once a day and tells you. Nothing downloads until you say so."),
          d: "M6 17h12l-1.5-2.5v-5a4.5 4.5 0 0 0-9 0v5z M10 20a2 2 0 0 0 4 0" },
        { value: "manual", label: qsTr("Only when I check"), tag: "",
          line: qsTr("Zirah never looks by itself. Press Check now in Control Panel when you want one."),
          d: "M19 9a7.5 7.5 0 1 0 1.3 5.5 M19.6 4v5.4h-5.4" }
    ]

    component Way: Tile {
        id: way
        required property var w
        readonly property bool on: (page.h.updates || "auto") === w.value
        big: true
        height: Math.max(70, wayText.implicitHeight + 24)
        edge: on && !Look.classic ? page.k.acc : Look.k.cardBorder
        edgeWidth: on && !Look.classic ? 2 : 1
        Radio {
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            on: way.on
        }
        Column {
            id: wayText
            x: 14 + 22 + 12; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 14 - 34
            spacing: 2
            Row {
                spacing: 8
                Text { anchors.verticalCenter: parent.verticalCenter; text: way.w.label; color: page.k.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Pill { anchors.verticalCenter: parent.verticalCenter; visible: !!way.w.tag; text: way.w.tag || ""; kind: "ok" }
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: way.w.line
                color: page.k.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
        PathIcon {
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            size: 22; lineWidth: 1.9
            color: way.on ? page.k.acc : page.k.muted
            path: way.w.d
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: page.host.updates = way.w.value
        }
        Accessible.role: Accessible.RadioButton
        Accessible.name: way.w.label
        Accessible.description: way.w.line
        Accessible.checked: way.on
        Accessible.onPressAction: page.host.updates = way.w.value
    }

    // What the step shows above its footer, scrolling in a window or screen too short
    // for it (a small screen at 150 %: 960 × 600 full screen, a 960 × 540 window)
    PageBody {
        anchors.fill: parent

        Column {
            width: parent.width
            spacing: 16

            StepHeader {
                width: parent.width
                eyebrow: page.host ? page.host.stepText("updates") + qsTr(" · NEW") : ""
                title: qsTr("How should updates come?")
                sub: qsTr("A new Zirah comes about once a week. It goes into the second copy of Zirah, so nothing changes until you restart.")
            }

            Column {
                width: parent.width
                spacing: 10
                Repeater {
                    model: page.ways
                    delegate: Way { required property var modelData; w: modelData; width: parent.width }
                }
            }
        }
    }

    Footer {
        anchors.bottom: parent.bottom
        width: parent.width
        icon: "M12 3l7 3v5c0 4.5-3 8.5-7 10c-4-1.5-7-5.5-7-10V6z"
        text: qsTr("Whichever you choose, you can skip a version or take it later. Control Panel › Updates & Recovery changes this.")
        Btn { text: qsTr("Back"); onClicked: page.host.back() }
        Btn { text: qsTr("Continue"); kind: "primary"; pad: 26; onClicked: page.host.next() }
    }
}
