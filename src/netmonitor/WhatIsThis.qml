import QtQuick
import Zirah.Ui
import Zirah.NetworkMonitor

// "What is this?" for one of an app's sites: the well-known service behind it,
// from Zirah's own list (nothing is looked up online), why it's blocked if
// it is, and links to block (or allow) it for this app or for every app.
Glass {
    id: pop
    kind: "menu"
    property var site: ({})
    property var app: ({})
    signal closeAsked()
    readonly property var t: Theme.t
    readonly property string appName: app.name || ""
    width: 330
    height: column.implicitHeight + 28
    radius: Look.square ? 0 : t.popRadius
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("What is %1?").arg(site.label || "")
    Keys.onEscapePressed: closeAsked()

    function escaped(s) {
        return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }
    function rule(appKey, verdict) {
        ruleFor(site, appKey, appName, verdict)
        closeAsked()
    }
    // (also the window's Site menu, for the site open here or chosen in the list)
    function ruleFor(s, appKey, name, verdict) {
        Network.setSiteRule(appKey, appKey === "*" ? "" : name, s.host || s.ip, verdict)
    }
    // Allowed or waiting: block it. Blocked by you: allow it again. Blocked by
    // a list, by Cloud drives' own walls (only its drives' servers) or by a
    // lending to a child (only the sites the owner ticked: src/lend):
    // nothing here. Waiting: either.
    function canBlockSite(s) { return !!s && s.action !== "deny" }
    function canAllowSite(s) {
        return !!s && ((s.action === "deny" && !String(s.why || "").startsWith("list:") && s.why !== "clouds" && s.why !== "lend") || s.action === "wait")
    }
    readonly property bool canBlock: canBlockSite(site)
    readonly property bool canAllow: canAllowSite(site)
    // The first link takes the keyboard when opened from it
    function focusFirst() { (canBlock ? blockApp : (canAllow ? allowApp : pop)).forceActiveFocus() }

    Column {
        id: column
        x: 14; y: 14
        width: parent.width - 28
        spacing: 6
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("What is %1?").arg(pop.site.label || "")
            color: pop.t.text
            font.family: pop.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            lineHeight: 1.2
            textFormat: Text.RichText
            text: pop.site.known
                  ? "<span style=\"font-weight:600\">" + pop.escaped(pop.site.service) + "</span>, " + pop.escaped(pop.site.what)
                    + (pop.site.use ? " " + pop.escaped(pop.site.use.replace("%1", pop.appName)) : "")
                  : qsTr("%1 isn’t one of the well-known services in Zirah’s built-in list, so Network Monitor can’t say more about it.")
                    .arg(pop.escaped(pop.site.label || ""))
            color: pop.t.text
            font.family: pop.t.font; font.pixelSize: Theme.fs(12)
        }
        Text {
            visible: text !== ""
            width: parent.width
            wrapMode: Text.Wrap
            lineHeight: 1.2
            text: pop.site.reason || ""
            color: pop.site.tone === "wait" ? (Look.mono ? pop.t.text : pop.t.warnDot) : (Look.mono ? pop.t.text : pop.t.danger)
            font.family: pop.t.font; font.pixelSize: Theme.fs(12)
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            lineHeight: 1.2
            text: pop.site.known ? qsTr("A well-known service, from Zirah’s built-in list. Nothing was looked up online.")
                                 : qsTr("Nothing was looked up online.")
            color: pop.t.muted
            font.family: pop.t.font; font.pixelSize: Theme.fs(12)
        }
        Flow {
            visible: pop.canBlock || pop.canAllow
            width: parent.width
            topPadding: 4
            spacing: 8
            LinkText {
                id: blockApp
                visible: pop.canBlock
                text: qsTr("Block for %1").arg(pop.appName)
                color: pop.t.style === "glass" ? pop.t.accent : Look.link
                onActivated: pop.rule(pop.app.key, "deny")
            }
            LinkText {
                visible: pop.canBlock
                text: qsTr("Block for every app")
                color: pop.t.style === "glass" ? pop.t.accent : Look.link
                onActivated: pop.rule("*", "deny")
            }
            // Blocked for every app (the block comes before any app's own answer):
            // allowing it again lifts that block, for every app
            LinkText {
                id: allowApp
                visible: pop.canAllow
                text: pop.site.everyApp ? qsTr("Allow again for every app") : qsTr("Allow for %1").arg(pop.appName)
                color: pop.t.style === "glass" ? pop.t.accent : Look.link
                onActivated: pop.rule(pop.site.everyApp ? "*" : pop.app.key, "allow")
            }
        }
    }
}
