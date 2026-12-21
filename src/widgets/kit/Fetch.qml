import QtQuick

// Text from the internet, not drawn: url, every (seconds, at least 60; 0:
// once), text, json (the text read as JSON, or null), status ("", "loading",
// "ok", "refused", "failed"), fetch(). Only https:// to a host in the
// widget's agreed online list; anything else is "refused" (and the walled
// program's network refuses it as well).
QtObject {
    id: f
    property string url: ""
    property int every: 0
    property string text: ""
    property var json: null
    property string status: ""

    readonly property int _limit: 1048576     // a megabyte of text at most

    function _allowed(u) {
        const m = /^https:\/\/([A-Za-z0-9.-]+)(:443)?([\/?#]|$)/.exec(u)
        if (!m) return false
        return WidgetFeed.online.indexOf(m[1].toLowerCase()) >= 0
    }
    function fetch() {
        if (url === "") return
        if (!_allowed(url)) {
            status = "refused"
            return
        }
        status = "loading"
        const asked = url
        const x = new XMLHttpRequest()
        x.onreadystatechange = function () {
            if (x.readyState !== XMLHttpRequest.DONE || asked !== f.url) return
            if (x.status >= 200 && x.status < 300) {
                const t = String(x.responseText)
                f.text = t.length > f._limit ? t.substring(0, f._limit) : t
                let j = null
                try { j = JSON.parse(f.text) } catch (e) { j = null }
                f.json = j
                f.status = "ok"
            } else {
                f.status = "failed"
            }
        }
        x.open("GET", url)
        x.send()
    }
    onUrlChanged: Qt.callLater(fetch)
    Component.onCompleted: if (url !== "") Qt.callLater(fetch)

    property Timer _timer: Timer {
        interval: Math.max(60, f.every) * 1000
        repeat: true
        running: f.every > 0 && f.url !== ""
        onTriggered: f.fetch()
    }
}
