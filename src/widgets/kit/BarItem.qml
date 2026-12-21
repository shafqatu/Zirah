import QtQuick

// A plugin's item on the top bar, not drawn here: it only says what to show
// (symbol, text, head, sub, rows) and Zirah's shell draws it, in the look.
// picked(name) when a row of its menu is clicked. The shell keeps text to 24
// characters, head and sub to 60, labels to 40, and 12 rows
// (src/widgets/CONTRACT.md).
QtObject {
    id: item
    property string symbol: ""
    property string text: ""
    property string head: ""
    property string sub: ""
    property list<MenuRow> rows
    signal picked(string name)

    function _data() {
        const out = []
        for (let i = 0; i < rows.length && out.length < 12; ++i) {
            const r = rows[i]
            if (!r) continue
            if (r.line) { out.push({ line: true }); continue }
            const row = { name: r.name, label: r.label }
            if (r.symbol !== "") row.symbol = r.symbol
            if (r.radio) row.radio = true
            if (r.check) row.check = true
            if (r.radio || r.check) row.on = r.on
            out.push(row)
        }
        return { symbol: symbol, text: text, head: head, sub: sub, rows: out }
    }
    property string _last: ""
    function _report() {
        const d = _data()
        const s = JSON.stringify(d)
        if (s === _last) return
        _last = s
        WidgetFeed.reportItem(d)
    }
    onSymbolChanged: Qt.callLater(_report)
    onTextChanged: Qt.callLater(_report)
    onHeadChanged: Qt.callLater(_report)
    onSubChanged: Qt.callLater(_report)
    onRowsChanged: Qt.callLater(_report)
    Component.onCompleted: Qt.callLater(_report)
    Component.onDestruction: WidgetFeed.reportItemGone()

    // A row's own changes (a radio turned on) are seen within half a second
    property Timer _watch: Timer {
        interval: 500
        repeat: true
        running: true
        onTriggered: item._report()
    }
    property Connections _clicks: Connections {
        target: WidgetFeed
        function onRowPicked(row) { item.picked(row) }
    }
}
