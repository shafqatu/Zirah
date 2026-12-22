import QtQuick
import Zirah.Ui
import Zirah.App

// The page's head, washed in its colour: the app's icon (or a line icon), what
// this is, a line under it, and the professor acting it out at the far end.
HeroCard {
    id: hero
    property string title: ""
    property string sub: ""
    property string more: ""
    property string appId: ""
    property string icon: ""               // a line icon instead of the app's
    property string move: "calm"
    property string moveText: ""
    property alias extra: extraRow.data    // something under the words (a picker)
    readonly property var p: Look.hue(hue)
    // Zirah's desktop (the bar, the dock, the shell) is no app with an icon: a screen stands for it
    readonly property string line: icon !== "" ? icon : appId === "org.zirah.Desktop" ? Look.more.computer : ""
    implicitHeight: Math.max(108, words.implicitHeight + 30)

    AppIcon {
        id: appTile
        visible: hero.line === ""
        x: 20; anchors.verticalCenter: parent.verticalCenter
        appId: hero.appId
        icon: "application-x-executable"
        size: 52
    }
    IconBox {
        visible: hero.line !== ""
        x: 20; anchors.verticalCenter: parent.verticalCenter
        size: 52
        hue: hero.hue
        path: hero.line
    }
    Column {
        id: words
        x: 88
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - x - 130
        spacing: 3
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: hero.title; textFormat: Text.PlainText
            color: hero.p.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.Bold
        }
        Text {
            visible: text !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: hero.sub; textFormat: Text.PlainText
            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
        }
        Text {
            visible: text !== ""
            width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
            text: hero.more; textFormat: Text.PlainText
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Item { id: extraRow; visible: children.length > 0; width: parent.width; height: childrenRect.height }
    }
    Professor {
        id: him
        anchors.right: parent.right; anchors.rightMargin: 12
        anchors.bottom: parent.bottom; anchors.bottomMargin: -2
        width: 112; height: 112
        move: hero.move
        description: hero.moveText
    }
}
