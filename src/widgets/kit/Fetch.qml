import QtQuick

// Text from the internet, not drawn: url, method ("GET", "HEAD", "POST"),
// body (a string, for POST), headers (an object; never Authorization,
// Cookie and the others Zirah keeps: they're dropped), every (seconds, at
// least 60; 0: once), text, json (the text read as JSON, or null), code (the
// site's status, 0 if none), status ("", "loading", "ok", "refused",
// "failed"), fetch(). Only https:// to a host in the widget's agreed online
// list; anything else is "refused" (and the walled program's network, or
// its courier, refuses it as well). A widget's key is never set here: Zirah
// adds it on the way out (src/widgets/CONTRACT.md, "Keys for widgets").
QtObject {
    id: f
    property string url: ""
    property string method: "GET"
    property string body: ""
    property var headers: ({})
    property int every: 0
    property string text: ""
    property var json: null
    property int code: 0
    property string status: ""

    readonly property int _limit: 1048576     // a megabyte of text at most
    readonly property var _zirahs: /^(authorization|proxy-.*|cookie2?|host|connection|content-length|transfer-encoding|te|trailer|upgrade|keep-alive|expect|via|forwarded|x-forwarded-.*|sec-.*|user-agent|accept-encoding|origin|referer|range|if-range|accept-charset|x-http-method-override|x-http-method|x-method-override)$/i

    function _allowed(u) {
        const m = /^https:\/\/([A-Za-z0-9.-]+)(:443)?([\/?#]|$)/.exec(u)
        if (!m) return false
        return WidgetFeed.online.indexOf(m[1].toLowerCase()) >= 0
    }
    function fetch() {
        if (url === "") return
        const verb = String(method).toUpperCase()
        if (!_allowed(url) || ["GET", "HEAD", "POST"].indexOf(verb) < 0) {
            status = "refused"
            return
        }
        status = "loading"
        const asked = url
        const x = new XMLHttpRequest()
        x.onreadystatechange = function () {
            if (x.readyState !== XMLHttpRequest.DONE || asked !== f.url) return
            f.code = x.status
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
        x.open(verb, url)
        const h = headers || {}
        for (const name in h) {
            if (_zirahs.test(name)) continue
            x.setRequestHeader(name, String(h[name]))
        }
        if (verb === "POST") x.send(String(body))
        else x.send()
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
