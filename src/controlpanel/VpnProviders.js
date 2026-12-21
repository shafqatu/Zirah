.pragma library

// The providers Add a VPN knows by name (the canvas board "Any VPN"): where
// each one gives out its files, and what it wants for signing in. Letters
// stand in for their signs; Zirah has nothing to do with any of them, and
// every other provider with a file works the same.
//
//  url     the page in the person's account that has the files, or their
//          site where that page couldn't be checked (then `where` is empty)
//  where   what that page or part is called there, in their own words
//  kind    what to take there: openvpn (.ovpn) or wireguard (.conf)
//  signIn  service (words of its own, shown on the same page), account (the
//          ones for their site), or "" (the file has all it needs)
//  files   true: the address downloads the files at once (no sign-in)
// Checked on 21 Dec 2026 against each provider's own help pages; some only as
// far as their sign-in page. IPVanish's site and Surfshark's exact page
// couldn't be reached from where it was checked (blocked by name there).
// Anyone can put in another address for a provider (VpnFinder.setPage).
const list = [
    { id: "nordvpn",    name: "NordVPN",      mark: "N",  hue: "#2563EB", kind: "openvpn",   signIn: "service", url: "https://my.nordaccount.com/dashboard/nordvpn/manual-configuration/", where: "Set up NordVPN manually" },
    { id: "protonvpn",  name: "Proton VPN",   mark: "P",  hue: "#7C3AED", kind: "wireguard", signIn: "",        url: "https://account.protonvpn.com/downloads", where: "WireGuard configuration" },
    { id: "mullvad",    name: "Mullvad",      mark: "M",  hue: "#B45309", kind: "wireguard", signIn: "",        url: "https://mullvad.net/en/account/wireguard-config", where: "WireGuard configuration" },
    { id: "surfshark",  name: "Surfshark",    mark: "S",  hue: "#0E7490", kind: "openvpn",   signIn: "service", url: "https://my.surfshark.com/vpn/manual-setup/main", where: "Manual setup" },
    { id: "expressvpn", name: "ExpressVPN",   mark: "E",  hue: "#BE123C", kind: "openvpn",   signIn: "service", url: "https://www.expressvpn.com/setup", where: "Manual Configuration" },
    { id: "pia",        name: "Private Internet Access", mark: "PI", hue: "#15803D", kind: "openvpn", signIn: "account", url: "https://www.privateinternetaccess.com/account/ovpn-config-generator", where: "OpenVPN Configuration Generator" },
    { id: "cyberghost", name: "CyberGhost",   mark: "C",  hue: "#A16207", kind: "openvpn",   signIn: "service", url: "https://my.cyberghostvpn.com/", where: "Configure Device" },
    { id: "windscribe", name: "Windscribe",   mark: "W",  hue: "#1D4ED8", kind: "openvpn",   signIn: "service", url: "https://windscribe.com/myaccount/config-generator#openvpn", where: "Config Generator" },
    { id: "airvpn",     name: "AirVPN",       mark: "A",  hue: "#0369A1", kind: "openvpn",   signIn: "",        url: "https://airvpn.org/generator/", where: "Config Generator" },
    { id: "azirevpn",   name: "AzireVPN",     mark: "AZ", hue: "#4338CA", kind: "wireguard", signIn: "",        url: "https://manager.azirevpn.com/", where: "" },
    { id: "fastestvpn", name: "FastestVPN",   mark: "F",  hue: "#B91C1C", kind: "openvpn",   signIn: "account", url: "https://support.fastestvpn.com/download/fastestvpn_ovpn/", where: "", files: true },
    { id: "hideme",     name: "hide.me",      mark: "H",  hue: "#0F766E", kind: "openvpn",   signIn: "account", url: "https://member.hide.me/", where: "" },
    { id: "ipvanish",   name: "IPVanish",     mark: "IP", hue: "#4D7C0F", kind: "openvpn",   signIn: "account", url: "https://www.ipvanish.com/", where: "" },
    { id: "ivpn",       name: "IVPN",         mark: "I",  hue: "#9F1239", kind: "wireguard", signIn: "",        url: "https://www.ivpn.net/account/wireguard-config", where: "WireGuard configuration" },
    { id: "ovpncom",    name: "OVPN",         mark: "O",  hue: "#0284C7", kind: "openvpn",   signIn: "account", url: "https://www.ovpn.com/en/configurations", where: "" },
    { id: "purevpn",    name: "PureVPN",      mark: "PU", hue: "#6D28D9", kind: "openvpn",   signIn: "service", url: "https://support.purevpn.com/en_US/manual-connection-setup/how-to-setup-purevpn-on-linux-ubuntu", where: "", signInWhere: "Member Area › Subscription" },
    { id: "torguard",   name: "TorGuard",     mark: "T",  hue: "#475569", kind: "openvpn",   signIn: "service", url: "https://torguard.net/tgconf.php?action=vpn-openvpnconfig", where: "OpenVPN Config Generator" },
    { id: "trustzone",  name: "Trust.Zone",   mark: "TZ", hue: "#047857", kind: "openvpn",   signIn: "service", url: "https://trust.zone/setup#manual_setup", where: "Manual setup" },
    { id: "unlimited",  name: "VPN Unlimited", mark: "U", hue: "#C2410C", kind: "openvpn",   signIn: "service", url: "https://my.keepsolid.com/", where: "Manual Configurations" },
    { id: "vyprvpn",    name: "VyprVPN",      mark: "V",  hue: "#1E40AF", kind: "openvpn",   signIn: "account", url: "https://support.vyprvpn.com/hc/en-us/articles/360038096131-Where-can-I-find-the-OpenVPN-files", where: "" }
]

// A provider's page: the person's own address for it, else Zirah's
function pageOf(p, own) { return (own && own[p.id]) || p.url }
function hostOf(url) { const m = /^https?:\/\/([^\/?#]+)/i.exec(url || ""); return m ? m[1].toLowerCase() : "" }
function byId(id) { return list.find((p) => p.id === id) || null }
function squeeze(s) { return (s || "").toLowerCase().replace(/[^a-z0-9]/g, "") }
// The ones a few letters could mean ("nor", "proton", "pia")
function matching(text) {
    const q = squeeze(text)
    if (q === "") return list
    return list.filter((p) => squeeze(p.name).indexOf(q) === 0 || p.id.indexOf(q) === 0 || (q.length > 2 && squeeze(p.name).indexOf(q) >= 0))
}
// Something that looks like a server's address (a name with a dot, or numbers)
function isAddress(text) {
    const s = (text || "").trim().replace(/^https?:\/\//i, "")
    return /^(\[[0-9a-f:]+\]|[a-z0-9-]+(\.[a-z0-9-]+)+)(:\d{1,5})?(\/\S*)?$/i.test(s) && !/\.(ovpn|conf|zip)$/i.test(s)
}

// The kinds a company or a server can have, as Work or school offers them
const kinds = [
    { id: "anyconnect", name: "Cisco AnyConnect", kind: "openconnect", proto: "anyconnect" },
    { id: "gp",         name: "GlobalProtect",    kind: "openconnect", proto: "gp" },
    { id: "fortinet",   name: "FortiGate",        kind: "openconnect", proto: "fortinet" },
    { id: "pulse",      name: "Ivanti / Pulse",   kind: "openconnect", proto: "pulse" },
    { id: "f5",         name: "F5 BIG-IP",        kind: "openconnect", proto: "f5" },
    { id: "nc",         name: "Juniper",          kind: "openconnect", proto: "nc" },
    { id: "ikev2",      name: "IKEv2",            kind: "ikev2",       proto: "" },
    { id: "sstp",       name: "SSTP",             kind: "sstp",        proto: "" },
    { id: "l2tp",       name: "L2TP",             kind: "l2tp",        proto: "" }
]
// A VPN's kind by name, for lists and facts
function kindName(v) {
    if (!v) return ""
    const k = kinds.find((x) => x.kind === v.kind && (x.kind !== "openconnect" || x.proto === v.proto))
    return k ? k.name : v.kind === "openvpn" ? "OpenVPN" : "WireGuard"
}
