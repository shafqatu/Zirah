import QtQuick
import Zirah.Ui
import Zirah.Shell

// The clock's "Apps" (the canvas board "NotifyAccess", step "From the clock"):
// every app that notified you, how often in the last 7 days, and Banners,
// List or Off for each, the noisiest first. The same list as Control Panel ›
// Notifications (Notifications.apps, notifications.h). Lies over the clock's
// panel; ‹ goes back to the list.
Rectangle {
    id: sheet
    signal back()
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    color: t.popSolid
    radius: t.popRadius
    focus: true
    Keys.onEscapePressed: sheet.back()
    // (clicks stay on the sheet)
    MouseArea { anchors.fill: parent }

    Column {
        id: head
        x: 14; y: 14
        width: parent.width - 28
        spacing: 2
        Row {
            spacing: 6
            Rectangle {
                id: backButton
                width: 26; height: 24; radius: sheet.square ? 0 : 5
                anchors.verticalCenter: parent.verticalCenter
                color: backMouse.containsMouse ? sheet.t.hover : "transparent"
                // An arrow: it turns with the panel for Urdu and Pashto (src/language)
                Text { property bool upright: false; anchors.centerIn: parent; text: "‹"; color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(18) }
                MouseArea { id: backMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            Accessible.role: Accessible.Button; Accessible.name: qsTr("Back to the notifications"); onClicked: sheet.back() }
                HoverTip { target: backButton; hovered: backMouse.containsMouse; text: qsTr("Back to the notifications") }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Apps that may notify you")
                color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            }
        }
        Text {
            leftPadding: 32
            width: parent.width
            text: qsTr("Every app that notified you, the last 7 days")
            color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
            wrapMode: Text.Wrap
        }
    }

    Flickable {
        id: flick
        x: 14; y: head.y + head.height + 12
        width: parent.width - 28
        height: foot.y - y - 10
        contentHeight: rows.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: rows
            width: flick.width
            spacing: 0
            Repeater {
                model: Notifications.apps
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property var a: modelData
                    readonly property bool off: a.mode === "off"
                    readonly property int peak: Math.max(1, Math.max.apply(null, a.week || [0]))
                    width: rows.width
                    height: 76
                    Rectangle { visible: row.index > 0; width: parent.width; height: 1; color: sheet.t.divider }
                    // The app
                    Item {
                        id: tile
                        y: 12
                        width: 28; height: 28
                        AppTile { anchors.fill: parent; size: 28; appId: row.a.appId || ""; icon: row.a.icon || ""; visible: appId !== "" || icon !== "" }
                        Rectangle {
                            anchors.fill: parent
                            visible: !(row.a.appId || row.a.icon)
                            radius: sheet.square ? 0 : 7
                            color: Qt.alpha(sheet.t.accent, 0.14)
                            PathIcon { anchors.centerIn: parent; size: 16; color: sheet.t.accent; path: "M18 16v-5a6 6 0 0 0-12 0v5l-2 2h16z M10 20.4a2 2 0 0 0 4 0" }
                        }
                    }
                    Column {
                        x: 38; y: 11
                        width: parent.width - x - chart.width - 10
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideRight; text: row.a.name || row.a.key
                               color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight
                               text: row.off ? qsTr("Not allowed") : qsTr("%n this week", "", row.a.total || 0)
                               color: row.off ? (sheet.mono ? sheet.t.text : sheet.t.danger) : sheet.t.muted
                               font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    // The last 7 days, oldest first; faint (dotted in Mono) for an app that's off
                    Row {
                        id: chart
                        anchors.right: parent.right
                        y: 14
                        height: 24
                        spacing: 3
                        Accessible.role: Accessible.Graphic
                        Accessible.name: qsTr("Last 7 days") + ": " + (row.a.week || []).join(", ")
                        Repeater {
                            model: row.a.week || []
                            delegate: Rectangle {
                                required property int modelData
                                anchors.bottom: parent.bottom
                                width: 6
                                height: Math.max(2, Math.round(24 * modelData / row.peak))
                                radius: sheet.square ? 0 : 1.5
                                color: row.off ? Qt.alpha(sheet.t.muted, 0.45) : (sheet.mono ? "#000000" : sheet.t.accent)
                                border.width: row.off && sheet.mono ? 1 : 0
                                border.color: "#000000"
                            }
                        }
                    }
                    Segmented {
                        x: 38; y: 44
                        width: parent.width - 38
                        itemHeight: 24; fontSize: 11.5
                        options: [{ label: qsTr("Banners"), value: "banners" }, { label: qsTr("List"), value: "list" }, { label: qsTr("Off"), value: "off" }]
                        current: row.a.mode
                        onPicked: (v) => Notifications.choose(row.a.key, v)
                    }
                }
            }
        }
    }

    Text {
        id: foot
        x: 14
        y: parent.height - height - 14
        width: parent.width - 28
        wrapMode: Text.Wrap
        text: qsTr("Off drops an app’s notifications; the app keeps working. Security questions and the last battery warnings always come through.")
        color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
    }
}
