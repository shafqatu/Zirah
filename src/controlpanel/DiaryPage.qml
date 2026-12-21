import QtQuick
import Zirah.Ui
import Zirah.ControlPanel

// Security Center › Diary (the canvas boards LockerDiary and LockerRewind;
// src/diary/CONTRACT.md): what every app did in its locker, and its whole
// locker put back to an earlier day. Its own places, after security/diary:
//   (nothing)            every locker, the last 7 days      DiaryEvery.qml
//   /KEY, /KEY/DATE      one app, today or that day         DiaryOne.qml
//   /KEY/back[/WAY]      put it back: pick a day            DiaryBack.qml
//   /settings            its settings                       DiarySettings.qml
Item {
    id: view
    property var page                    // SecurityPage, for the way back
    property var host
    property string part: ""
    readonly property var parts: part.split("/")
    readonly property string key: parts[0] === "settings" ? "" : parts[0]
    // An app that's gone and left nothing written down: every locker instead
    readonly property bool nobody: key !== "" && Diary.answered && !Diary.silent && (Diary.day.failed !== undefined || (Diary.day.key === key && Diary.day.here === false))
                                   && !(Diary.week.apps || []).some((a) => a.key === key)
    readonly property bool known: key === "" || !Diary.answered || (/^(windows|flatpak|box):./.test(key) && !nobody)
    readonly property string at: parts[0] === "settings" ? "settings" : key === "" || !known ? "every" : parts[1] === "back" ? "back" : "one"
    implicitHeight: loader.item ? loader.item.implicitHeight : 200
    height: implicitHeight

    // To another of them, so that Back on the title bar comes back here
    function go(to) { if (host) host.open("security/diary" + (to ? "/" + to : "")) }
    function open(key, rest) { go(key + (rest ? "/" + rest : "")) }
    function mayUse(key) {
        if (key.startsWith("windows:") && host) host.open("software/windows/" + key.slice(8))
        else Diary.openMayUse(key)
    }

    Component.onCompleted: { Diary.watching(true); if (Diary.picture === "done" || Diary.picture === "going") go("windows:tinytasks-1a2b/back") }
    Component.onDestruction: Diary.watching(false)
    Connections { target: Diary; function onSaid(text) { if (view.host) view.host.toast(text) } }

    Loader {
        id: loader
        width: parent.width
        source: view.at === "settings" ? "DiarySettings.qml" : view.at === "back" ? "DiaryBack.qml" : view.at === "one" ? "DiaryOne.qml" : "DiaryEvery.qml"
        onLoaded: item.owner = view
    }
}
