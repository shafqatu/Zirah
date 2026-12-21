import QtQuick
import Zirah.Ui

// What's being packed, while the window asks: which folders, accounts and
// passwords stay, the day back, where it waits. Nothing happens before "Seal
// and take it off".
QtObject {
    id: plan
    property string name: Travel.monthTrip(new Date())
    property date back: new Date(Date.now() + 14 * 86400000)
    property var home: ({})                  // keys of what stays: "Work", "Pictures/Family", "mail:…", "clouds", "sites"
    property var parted: ({})                // folders opened into theirs
    property bool keysStay: true             // some passwords stay (else they all come along)
    property var come: ({})                  // the passwords that come along, by id
    property bool picked: false              // the suggestions were filled in
    property string kind: "drive"
    property string drive: ""
    property string second: ""
    property string ssh: ""
    property string cloud: ""
    property string password: ""

    readonly property var folders: Travel.look.folders || []
    readonly property var accounts: Travel.look.accounts || []
    readonly property var sizes: Travel.sizes
    readonly property int keysHere: { let n = 0; for (const p of Travel.passwords) if (!keysStay || come[p.id]) ++n; return n }
    readonly property int keysHome: Travel.passwords.length - keysHere

    function size(path) { return (sizes[path] || {}).bytes || 0 }
    function known(path) { return sizes[path] !== undefined }
    function put(key, stays) {
        if (key === "passwords") { keysStay = stays; return }
        const h = Object.assign({}, home)
        if (stays) h[key] = true
        else delete h[key]
        home = h
    }
    function part(key) {
        const folder = String(key).replace(/\/…$/, ""), p = Object.assign({}, parted), h = Object.assign({}, home)
        if (p[folder]) { delete p[folder]; for (const k of Object.keys(h)) if (k.startsWith(folder + "/")) delete h[k] }
        else { p[folder] = true; delete h[folder] }
        parted = p; home = h
    }
    function pictures(f) {
        const s = f.standard
        if (s === "documents") return { fx: "documents" }
        if (s === "downloads") return { fx: "downloads" }
        if (s === "pictures") return { fx: "pictures" }
        if (s === "music") return { fx: "audioplayer" }
        if (s === "videos") return { fx: "videoplayer" }
        if (s === "desktop") return { fx: "desktop" }
        return { fx: "files" }
    }
    readonly property var tiles: {
        const out = []
        for (const f of folders) {
            const pic = pictures(f)
            if (f.standard && known(f.path) && (sizes[f.path] || {}).files === 0 && !f.inside.length) continue
            if (parted[f.path]) {
                let parts = 0
                for (const p of f.inside) {
                    parts += size(p)
                    out.push(Object.assign({ key: p, label: p.replace("/", " › "), sub: known(p) ? Travel.sizeText(size(p)) : "", home: !!home[p] }, pic))
                }
                out.push(Object.assign({ key: f.path + "/…", label: f.name, sub: known(f.path) ? qsTr("Loose files, %1").arg(Travel.sizeText(Math.max(0, size(f.path) - parts))) : qsTr("Loose files"), home: false, fixed: true, together: true }, pic))
                continue
            }
            out.push(Object.assign({ key: f.path, label: f.name, sub: known(f.path) ? Travel.sizeText(size(f.path)) : "…", home: !!home[f.path], parts: f.inside.length > 0 }, pic))
        }
        const n = Travel.passwords.length, read = Travel.passwordsRead
        out.push({ key: "passwords", label: qsTr("Passwords"), fx: "passwords", home: false, fixed: keysStay,
                   sub: !keysStay ? qsTr("All of them") : read ? qsTr("%1 of %2").arg(keysHere).arg(n) : qsTr("The ones you pick") })
        if (keysStay) out.push({ key: "passwords", label: qsTr("Passwords"), fx: "passwords", home: true, sub: read ? qsTr("%1 of %2").arg(keysHome).arg(n) : qsTr("The rest") })
        for (const a of accounts) {
            const h = !!home[a.key]
            const pic = a.kind === "mail" ? { fx: "mail" } : a.kind === "clouds" ? { d: TravelLook.icons.cloud, hue: "#0891B2" } : { d: VirusLook.icons.globe, hue: "#EA580C" }
            out.push(Object.assign({ key: a.key, label: a.label, sub: h && a.kind !== "sites" ? qsTr("Signed out") : a.detail || qsTr("Signed in"), home: h }, pic))
        }
        out.push({ key: "apps", label: qsTr("Every app"), sub: qsTr("As they are"), fx: "software", home: false, fixed: true })
        return out
    }
    readonly property var along: tiles.filter((t) => !t.home)
    readonly property var stay: tiles.filter((t) => t.home)
    readonly property real homeBytes: { let n = 0; for (const k of Object.keys(home)) n += size(k); return n }
    readonly property real alongBytes: { let n = 0; for (const f of folders) n += size(f.path); return Math.max(0, n - homeBytes) }
    readonly property var homeFolders: Object.keys(home).filter((k) => !k.startsWith("mail:") && k !== "clouds" && k !== "sites")
    readonly property var homeAccounts: Object.keys(home).filter((k) => k.startsWith("mail:") || k === "clouds" || k === "sites")
    readonly property bool something: homeFolders.length + homeAccounts.length > 0 || (keysStay && (keysHome > 0 || !Travel.passwordsRead))

    readonly property var driveNow: { for (const d of Travel.drives) if (d.uuid === drive) return d; return null }
    readonly property var cloudNow: { for (const c of Travel.look.clouds || []) if (c.id === cloud) return c; return null }
    readonly property bool placed: kind === "drive" ? driveNow !== null : kind === "ssh" ? /^[^@\s]+@[^@\s]+$/.test(ssh) : cloudNow !== null

    function suggest() {
        if (picked || !Travel.passwordsRead) return
        const c = {}
        for (const p of Travel.passwords) if (p.suggested) c[p.id] = true
        come = c
        picked = true
    }
    function toJson() {
        const place = kind === "drive" ? { kind: "drive", label: driveNow ? driveNow.label : "", driveUuid: drive }
                    : kind === "ssh" ? { kind: "ssh", target: ssh } : { kind: "cloud", target: cloud, label: cloudNow ? cloudNow.label : "" }
        let two = null
        for (const d of Travel.drives) if (kind === "drive" && second !== "" && d.uuid === second && second !== drive) two = { kind: "drive", label: d.label, driveUuid: d.uuid }
        return { name: name, back: Qt.formatDate(back, "yyyy-MM-dd"), folders: homeFolders, accounts: homeAccounts, come: keysStay ? Object.keys(come) : ["*"], place: place, second: two || ({}) }
    }
    /** A trip that was stopped before anything left: as it was asked. */
    function from(p) {
        if (!p || !p.place) return
        const h = {}, o = {}
        for (const f of p.folders || []) { h[f] = true; if (f.indexOf("/") > 0) o[f.split("/")[0]] = true }
        for (const a of p.accounts || []) h[a] = true
        home = h; parted = o
        name = p.name || name
        if (p.back) back = new Date(p.back + "T12:00:00")
        keysStay = (p.come || [])[0] !== "*"
        const c = {}
        if (keysStay) for (const id of p.come || []) c[id] = true
        come = c; picked = true
        kind = p.place.kind || "drive"
        drive = p.place.driveUuid || ""
        second = (p.second || {}).driveUuid || ""
        if (kind === "ssh") ssh = String(p.place.target).split(":")[1] || ""
        if (kind === "cloud") cloud = (String(p.place.target).match(/^rclone:fxc-([^:]+):/) || [])[1] || ""
    }
}
