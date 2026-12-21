import QtQuick

// A row of a BarItem's menu: name (what picked() says), label, symbol, a
// radio or a check mark (on), or a line between rows (line: true).
QtObject {
    property string name: ""
    property string label: ""
    property string symbol: ""
    property bool radio: false
    property bool check: false
    property bool on: false
    property bool line: false
}
