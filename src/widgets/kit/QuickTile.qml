import QtQuick

// A tile in Quick settings, not drawn here: symbol, text, sub, on; Zirah's
// shell draws it. clicked() when it's clicked.
QtObject {
    id: tile
    property string symbol: ""
    property string text: ""
    property string sub: ""
    property bool on: false
    signal clicked()

    property string _last: ""
    function _report() {
        const d = { symbol: symbol, text: text, sub: sub, on: on }
        const s = JSON.stringify(d)
        if (s === _last) return
        _last = s
        WidgetFeed.reportTile(d)
    }
    onSymbolChanged: Qt.callLater(_report)
    onTextChanged: Qt.callLater(_report)
    onSubChanged: Qt.callLater(_report)
    onOnChanged: Qt.callLater(_report)
    Component.onCompleted: Qt.callLater(_report)
    Component.onDestruction: WidgetFeed.reportTileGone()

    property Connections _clicks: Connections {
        target: WidgetFeed
        function onTileClicked() { tile.clicked() }
    }
}
