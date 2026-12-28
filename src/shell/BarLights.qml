import QtQuick
import Zirah.Ui
import Zirah.Shell

// The lights that come and go, together as one item of the top bar (the
// canvas board "TopBarYourWay", 21 Dec 2026): each shows only while
// something happens. The camera and microphone, remote access, recording,
// Cast, a sign-in coming back to a Linux box and the screen reader always
// show while they are on; the others can
// be switched off (Shell.topBar.lightsOff: music, timer, event, phone,
// clouds, travel, once, keys).
// A slot is never hidden, only 0 wide: the lights work out their width from
// their own visibility (width: visible ? … : 0), which a hidden slot would
// take from them for good. So each slot carries the spacing after it, and
// the item is that much narrower than the row.
Item {
    id: lights
    property var sz: ({ cap: 26, font: 13 })
    property var pal: ({})
    property int level: 0
    signal act(string action, Item from)
    readonly property real spacing: 6
    implicitWidth: Math.max(0, row.implicitWidth - spacing)
    implicitHeight: sz.cap
    readonly property var off: Shell.topBar.lightsOff || []
    function on(name) { return off.indexOf(name) < 0 }
    // The widths the bar plans with, at each of its levels (TopBar.qml), made
    // only of what doesn't change with the level, so its choice can't feed back
    // on itself: a light with a shorter look gives both (fullWidth, and
    // compactWidth for level 2 and tighter; one without compactWidth is
    // planned full width there too, too wide rather than too narrow); the
    // others are as wide at every level. The camera's and remote access's lights are measured with the
    // status items, at each level (TopBar.qml): only their spacing counts here.
    readonly property var plan: {
        const w = [0, 0, 0, 0], n = [0, 0, 0, 0]
        for (let i = 0; i < row.children.length; ++i) {
            const c = row.children[i]
            if (!c.allowed || !c.item) continue
            const it = c.item
            for (let l = 0; l < 4; ++l) {
                if (it === watched) { if (watched.implicitWidth > 0) ++n[l]; continue }
                const at = it.fullWidth === undefined ? it.width : l >= 2 && it.compactWidth !== undefined ? it.compactWidth : it.fullWidth
                if (at > 0) { w[l] += at; ++n[l] }
            }
        }
        return w.map((x, l) => x + Math.max(0, n[l] - 1) * spacing)
    }
    // Where Just this once's and Travel's pills are, for their lists (TopBar.qml)
    readonly property Item onceItem: once.shown ? once.item : null
    readonly property Item travelItem: travel.shown ? travel.item : null

    component Slot: Item {
        id: slot
        property bool allowed: true
        default property Item item
        readonly property bool shown: allowed && item !== null && item.width > 0
        visible: allowed && item !== null
        width: shown ? item.width + lights.spacing : 0
        height: lights.sz.cap
        children: item ? [item] : []
        onItemChanged: if (item) item.anchors.verticalCenter = slot.verticalCenter
    }

    Row {
        id: row
        height: lights.sz.cap
        // The camera, microphone or recorded sound in use, and remote access (barmodel.js: priv, remote)
        Slot {
            StatusArea {
                id: watched
                order: ["priv", "remote"]
                level: lights.level
                onAct: (action) => lights.act(action, watched)
            }
        }
        Slot { allowed: lights.on("timer"); TimerLight { id: timer; sz: lights.sz; onAct: (action) => lights.act(action, timer) } }
        Slot { allowed: lights.on("clouds"); CloudsLight { id: clouds; sz: lights.sz; onAct: (action) => lights.act(action, clouds) } }
        Slot { allowed: lights.on("event"); NextEventLight { id: nextEvent; sz: lights.sz; onAct: (action) => lights.act(action, nextEvent) } }
        Slot { ReaderLight { sz: lights.sz } }
        // Read aloud reading (Super+R, readaloud.h): violet, as the screen reader's
        Slot { ReadAloudLight { sz: lights.sz } }
        Slot { allowed: lights.on("music"); MediaLight { id: media; sz: lights.sz; compact: lights.level >= 2; onAct: (action) => lights.act(action, media) } }
        Slot { CastLight { id: cast; sz: lights.sz; onAct: (action) => lights.act(action, cast) } }
        // A sign-in coming back to a Linux box, while its return port is open (SignInLight.qml)
        Slot { id: signin; SignInLight { id: signinLight; sz: lights.sz; compact: lights.level >= 2; onAct: (action) => lights.act(action, signinLight) } }
        // Live captions listening show as the recording light's "Sound · Live
        // captions" (it records the computer's sound): no light of their own
        Slot { CaptureLight { id: capture; sz: lights.sz; pal: lights.pal; onAct: (action) => lights.act(action, capture) } }
        Slot { allowed: lights.on("keys"); KeysLight { sz: lights.sz; pal: lights.pal } }
        Slot { allowed: lights.on("phone"); PhoneLight { id: phone; sz: lights.sz; compact: lights.level >= 2; onAct: (action) => lights.act(action, phone) } }
        Slot { allowed: lights.on("games"); GameLight { sz: lights.sz; compact: lights.level >= 2 } }
        Slot { id: travel; allowed: lights.on("travel"); TravelLight { id: travelLight; sz: lights.sz; compact: lights.level >= 2; onAct: (action) => lights.act(action, travelLight) } }
        Slot { id: once; allowed: lights.on("once"); OnceLight { id: onceLight; sz: lights.sz; compact: lights.level >= 2; onAct: (action) => lights.act(action, onceLight) } }
        // A workflow running, and how one ended (WorkflowLight.qml; always shows while it runs)
        Slot { WorkflowLight { id: workflow; sz: lights.sz; onAct: (action) => lights.act(action, workflow) } }
    }
}
