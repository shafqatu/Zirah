import QtQuick
import Zirah.Ui
import Zirah.Installer

// One line with a small icon before it (the walls, the store card's reasons)
Item {
    id: row
    property string path: Look.icons.check
    property color ink: Look.ok
    property string text: ""
    property string sub: ""
    property real fontSize: 12
    width: parent ? parent.width : 200
    implicitHeight: Math.max(16, texts.implicitHeight)
    PathIcon { y: 1; size: 14; lineWidth: 2.2; path: row.path; color: row.ink }
    Column {
        id: texts
        x: 22; width: parent.width - 22
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: row.text
            color: Theme.c.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(row.fontSize); font.weight: row.sub !== "" ? Font.DemiBold : Font.Normal
        }
        Text {
            visible: row.sub !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: row.sub
            color: Theme.c.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(row.fontSize - 1)
        }
    }
}
