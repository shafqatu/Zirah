import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// The code was right: who it says it is, and how much they may do. Nothing is
// shown until "Let … in". Anyone can type a name, and the door says so. After a
// call or a message (Asked.risky) it says so in red, Send away is the main
// button, and the friend may only see, or see and point.
PageBody {
    id: page
    spacing: 13
    readonly property string who: Asked.friendName
    readonly property bool risky: Asked.risky
    property string may: "point"
    property bool one: false            // one window instead of the whole screen
    property int windowId: -1
    property string windowTitle: ""
    readonly property var chosen: Asked.windows.find((w) => w.id === windowId) ?? null
    // (the window that was picked may have been closed since: then nobody is
    // let in to see the whole screen instead)
    readonly property bool sure: !one || chosen !== null
    property bool awake: false
    // An Enter still on its way from another window doesn't open the door
    Timer { running: page.visible && page.Window.active; interval: 1500; onTriggered: page.awake = true }
    function letIn() { if (sure) Asked.letIn(risky && may === "use" ? "point" : may, one, one ? windowId : 0) }
    function whole() { one = false; windowId = -1; windowTitle = "" }
    function chooseWindow() { sheet.open() }
    note: qsTr("You decide whom you let in. Zirah can’t check who this is.")
    link: qsTr("Who’s responsible")
    onLinkClicked: Asked.showWords()
    onEnterPressed: if (awake) { if (risky) Asked.sendAway(); else letIn() }

    HeroCard {
        id: hero
        Layout.fillWidth: true
        Layout.preferredHeight: Math.max(118, words.implicitHeight + 30)
        Rectangle {
            id: face
            x: 26; anchors.verticalCenter: parent.verticalCenter
            width: 70; height: 70; radius: 35
            color: FriendLook.samFill
            Text { anchors.centerIn: parent; text: (Array.from(page.who)[0] || "?").toUpperCase(); textFormat: Text.PlainText; color: FriendLook.onFill; font.family: Theme.t.font; font.pixelSize: 32; font.weight: Font.Bold; Accessible.ignored: true }
        }
        TwoLines {
            id: words
            anchors { left: face.right; leftMargin: 20; right: locked.left; rightMargin: 20; verticalCenter: parent.verticalCenter }
            spacing: 4; heading: true
            title: qsTr("%1 is at the door").arg(page.who); titleSize: 24; titleWeight: Font.Bold; titleColor: FriendLook.samInk
            text: qsTr("The code was right. But anyone can type a name: is it %1’s own voice, on a number you know?").arg(page.who); textSize: 13.5; textColor: Theme.c.text
        }
        Row {
            id: locked
            anchors { right: parent.right; rightMargin: 26; verticalCenter: parent.verticalCenter }
            spacing: 8
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; path: FriendLook.icons.lock; color: FriendLook.okInk }
            Text { width: Math.min(implicitWidth, hero.width * 0.28); wrapMode: Text.Wrap; text: qsTr("Locked between you two"); color: FriendLook.okInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        }
    }
    StripCard {
        visible: page.risky
        Layout.fillWidth: true
        icon: FriendLook.icons.warn
        text: qsTr("<b>You said someone rang or wrote to you first.</b> If you’re not sure who %1 really is, send them away. Nothing has been shown yet.").arg(FriendLook.plain(page.who))
    }
    Text {
        Layout.fillWidth: true; Layout.topMargin: 2
        text: qsTr("How much may %1 do?").arg(page.who); textFormat: Text.PlainText; wrapMode: Text.Wrap
        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold
        Accessible.role: Accessible.Heading
    }
    RowLayout {
        Layout.fillWidth: true; Layout.fillHeight: true
        spacing: 14
        Repeater {
            model: [{ may: "see", title: qsTr("Only see"), text: qsTr("%1 looks while you do it").arg(page.who) },
                    { may: "point", title: qsTr("See and point"), text: qsTr("%1 can circle things and leave a note on your screen").arg(page.who) },
                    { may: "use", title: qsTr("Use it with you"), text: page.risky ? qsTr("Not after a call or a message. Next time, ring %1 yourself.").arg(page.who)
                                                                                   : qsTr("%1’s mouse and keys work too. You can also allow this later").arg(page.who) }]
            delegate: PictureCard {
                id: much
                required property var modelData
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: 100
                Layout.minimumHeight: 190
                choice: true
                enabled: !(page.risky && modelData.may === "use")
                opacity: enabled ? 1 : 0.55
                on: page.may === modelData.may
                hue: FriendLook.teal; ring: FriendLook.samFill
                title: modelData.title; text: modelData.text
                titleSize: 14.5; footHeight: 88
                artWidth: 248; artHeight: 140
                onPicked: page.may = modelData.may
                ScreenArt { may: much.modelData.may }
            }
        }
    }
    PlainCard {
        Layout.fillWidth: true
        implicitHeight: Math.max(58, seen.implicitHeight + 26)
        RowLayout {
            id: seen
            anchors { left: parent.left; leftMargin: 18; right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
            spacing: 12
            Text { Layout.fillWidth: !page.one; text: qsTr("What %1 sees").arg(page.who); textFormat: Text.PlainText; wrapMode: Text.Wrap; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Image {
                visible: page.one && page.chosen !== null && !!page.chosen.icon
                Layout.leftMargin: 8
                Layout.preferredWidth: 24; Layout.preferredHeight: 24
                source: page.chosen?.icon ? "image://themeicon/" + page.chosen.icon : ""
                sourceSize: Qt.size(48, 48)
                Accessible.ignored: true
            }
            Text {
                visible: page.one
                Layout.fillWidth: true
                text: page.chosen ? page.chosen.title : page.windowTitle !== "" ? qsTr("“%1” is closed").arg(page.windowTitle) : ""
                textFormat: Text.PlainText; elide: Text.ElideRight
                color: page.chosen ? Theme.c.text : FriendLook.warnInk
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
            LinkText { visible: page.one; text: qsTr("Choose another…"); property string command: "chooseWindow"; onClicked: sheet.open() }
            Item {
                implicitWidth: pick.implicitWidth; implicitHeight: pick.implicitHeight
                activeFocusOnTab: true
                Accessible.role: Accessible.PageTabList
                Accessible.name: qsTr("What %1 sees").arg(page.who)
                Keys.onLeftPressed: page.whole()
                Keys.onRightPressed: if (!page.one) sheet.open()
                Keys.onSpacePressed: if (page.one) page.whole(); else sheet.open()
                Rectangle { visible: parent.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: pick.radius + (pick.radius > 0 ? 3 : 0); color: "transparent"; border.width: 2; border.color: FriendLook.accent }
                Segmented {
                    id: pick
                    fontSize: 12.5
                    options: [{ label: qsTr("The whole screen"), value: false }, { label: qsTr("One window…"), value: true }]
                    current: page.one
                    onPicked: (one) => { if (one) sheet.open(); else page.whole() }
                }
            }
        }
    }
    PlainCard {
        id: always
        Layout.fillWidth: true
        implicitHeight: things.implicitHeight + 26
        Flow {
            id: things
            anchors { left: parent.left; leftMargin: 18; right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
            spacing: 22
            readonly property real words: covered.implicitWidth + 4 * spacing + icons
            property real icons: 0
            Text {
                id: covered
                height: 28; verticalAlignment: Text.AlignVCenter
                // Pushes the four to the right edge, as long as they all fit
                width: Math.max(implicitWidth, things.width - things.icons - 4 * things.spacing - 1)
                text: qsTr("Always covered"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
            }
            Repeater {
                id: four
                model: [{ d: FriendLook.icons.key, hue: FriendLook.green, text: qsTr("Passwords") }, { d: FriendLook.icons.shield, hue: FriendLook.red, text: qsTr("Administrator questions") },
                        { d: FriendLook.icons.lock, hue: FriendLook.slate, text: qsTr("The lock screen") }, { d: FriendLook.icons.bell, hue: FriendLook.amber, text: qsTr("Notifications") }]
                delegate: Row {
                    id: never
                    required property var modelData
                    spacing: 9
                    onImplicitWidthChanged: things.measure()
                    IconBox { size: 28; path: never.modelData.d; hue: never.modelData.hue }
                    Text { height: 28; verticalAlignment: Text.AlignVCenter; text: never.modelData.text; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
                }
                onCountChanged: things.measure()
            }
            function measure() {
                let sum = 0
                for (let i = 0; i < four.count; ++i) { const it = four.itemAt(i); if (it) sum += it.implicitWidth }
                icons = sum
            }
            Component.onCompleted: measure()
        }
    }
    WindowSheet {
        id: sheet
        parent: page                    // over the whole page, not in its column
        anchors.fill: parent
        onPicked: (id, title) => { page.windowId = id; page.windowTitle = title; page.one = true }
    }
    buttons: [
        PushButton { visible: !page.risky; text: qsTr("Send away"); property string command: "sendAway"; onClicked: Asked.sendAway() },
        PushButton { primary: !page.risky; enabled: page.sure; text: qsTr("Let %1 in").arg(FriendLook.plain(page.who)); property string command: "letIn"; onClicked: page.letIn() },
        PushButton { visible: page.risky; primary: true; text: qsTr("Send away"); property string command: "sendAway"; onClicked: Asked.sendAway() }
    ]
}
