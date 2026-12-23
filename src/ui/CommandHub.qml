pragma Singleton
import QtQuick

// Where an app's command lists (CommandList.qml) meet the app base
// (src/common/commandbridge.h): the top bar asks the app for the list of the
// window used last, Help › opens Zirah Help, and the check
// (scripts/check-commands.py) reads every list. In the shell and the greeter
// nothing is here (no lists, no host).
QtObject {
    // Every command list there is now
    property list<QtObject> lists
    // Set by the app base: Appearance (src/common/zirahapp.h), for openHelp() and reportProblem()
    property var host: null
    // Help › Report a Problem… (only while the problem reports are on this computer)
    property bool canReport: false

    function add(list) {
        for (let i = 0; i < lists.length; ++i) if (lists[i] === list) return
        lists.push(list)
    }
    function remove(list) {
        const kept = []
        for (let i = 0; i < lists.length; ++i) if (lists[i] !== list) kept.push(lists[i])
        lists = kept
    }
    // "app:org.zirah.Notes", "find:printer" or "" (Help's first page)
    function openHelp(about) { if (host) host.openHelp(about) }
    function reportProblem() { if (host && canReport) host.reportProblem() }
    // The shell's Window card for this window (in front), under its row at x on
    // the screen: Pin on Top and the snap layouts, as every window's. False when
    // the shell can't be asked (a sealed app): the window's own Window menu then
    function windowMenu(win, x) { return !!host && host.windowMenu(win, x) }
}
