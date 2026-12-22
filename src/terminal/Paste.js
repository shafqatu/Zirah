.pragma library

// Paste with a look first (Terminal 0.9.6). check() reads what a person is
// about to paste and says whether Terminal should show it first (PasteCard):
// when it is more than one line, or when a line needs a look (it runs as
// root, runs a script from the internet, deletes everything, writes onto a
// disk…). One harmless line pastes at once, as before; a full-screen program
// (an editor, less, htop) gets its paste unasked.
//
//   check(text, inFullScreenProgram, tr) →
//     { ask, lines: [{ n, text, warn }], why: [{ n, tag: "Line 2", text }],
//       count (lines with something on them), first (the first such line's n),
//       risky (how many lines need a look) }
//
// The reasons are written in English below and marked for translation under
// the card's name (QT_TRANSLATE_NOOP("PasteCard", …)); the card passes its
// qsTr as `tr`, which turns them into the person's language.

// ---- the rules ------------------------------------------------------------------
// Each line gets one reason, the most serious that fits (the higher `weight`).

// Words that run the rest of the command as root
var ROOT = ["sudo", "doas", "run0", "pkexec", "su"]
// Their options that take a value (sudo -u anna, doas -C file, run0 --user=…)
var ROOT_VALUE = ["-u", "-g", "-h", "-p", "-C", "-D", "-r", "-t", "-U", "-T", "--user", "--group", "--chdir", "--prompt"]
// Words before a command that leave it the same command (time make, env X=1 rm …)
var WRAPPERS = ["env", "time", "nohup", "exec", "command", "builtin", "nice", "ionice", "stdbuf", "xargs"]
// Package managers, and what their subcommand does
var PACKAGES = ["apt", "apt-get", "aptitude", "dnf", "yum", "zypper", "snap", "flatpak", "pip", "pip3"]
var REMOVES = ["purge", "remove", "autoremove", "erase", "uninstall", "rm"]
var INSTALLS = ["install", "reinstall", "localinstall"]

// curl or wget piped straight into a shell or an interpreter, with sudo or not:
//   curl -fsSL https://… | sh        wget -qO- … | sudo -E bash -
var PIPED = /\b(?:curl|wget)\b[^|]*\|\s*(?:(?:sudo|doas)\s+(?:-\S+\s+)*)?(?:env\s+(?:\S+=\S*\s+)*)?(?:\S*\/)?(?:(?:ba|z|da|k|fi|tc|c)?sh|python[0-9.]*|perl|ruby|node|php)(?![\w-])/
// …or run from inside one:  bash <(curl …)   sh -c "$(wget -qO- …)"   eval "$(curl …)"
var INSIDE = /\b(?:(?:ba|z|da|k)?sh|python[0-9.]*|eval|source)\s[^;|&]*?(?:<\(|\$\(|`)\s*(?:curl|wget)\b/
// Writing over a whole disk with a redirect:  cat image > /dev/sda
var DISK_REDIRECT = /(?:^|[^>&0-9])>\s*\/dev\/(?:sd|hd|vd|xvd|nvme|mmcblk|disk|mapper)/
// The fork bomb  :(){ :|:& };:
var FORK_BOMB = /:\s*\(\s*\)\s*\{/
// What rm -rf may not be pointed at without a look: everything, home, all here, the system's folders
var BROAD = /^(?:\/\*?|~\/?\*?|\*|\.\*|\$HOME\/?\*?|\$\{HOME\}\/?\*?|\/(?:bin|boot|dev|etc|home|lib\w*|opt|root|sbin|srv|sys|usr|var)\/?\*?)$/

var WEIGHT = { fork: 6, disk: 5, rm: 4, piped: 3, chmod: 2, root: 1 }

// ---- the reasons, in English (translated by the card) ---------------------------------
var SAY = {
    fork: QT_TRANSLATE_NOOP("PasteCard", "Starts copies of itself until the computer stops answering."),
    disk: QT_TRANSLATE_NOOP("PasteCard", "Writes straight onto a disk."),
    rm: QT_TRANSLATE_NOOP("PasteCard", "Deletes files without asking, and can’t be undone."),
    piped: QT_TRANSLATE_NOOP("PasteCard", "Downloads a script from the internet and runs it straight away."),
    chmod: QT_TRANSLATE_NOOP("PasteCard", "Lets everyone change these files."),
    // %1: sudo, doas, run0, pkexec or su
    root: QT_TRANSLATE_NOOP("PasteCard", "Runs as root with %1."),
    rootRemoves: QT_TRANSLATE_NOOP("PasteCard", "Runs as root with %1: it removes a program."),
    rootInstalls: QT_TRANSLATE_NOOP("PasteCard", "Runs as root with %1: it installs a program."),
    rootDeletes: QT_TRANSLATE_NOOP("PasteCard", "Runs as root with %1: it deletes files."),
    rootOwners: QT_TRANSLATE_NOOP("PasteCard", "Runs as root with %1: it changes who may use files."),
    rootWrites: QT_TRANSLATE_NOOP("PasteCard", "Runs as root with %1: it writes to a file."),
    // %1: a line's number
    tag: QT_TRANSLATE_NOOP("PasteCard", "Line %1")
}

// ---- reading a line ------------------------------------------------------------------

// The commands in a line: what comes after ; && || | & ( $( ` and braces
function commandsIn(line) {
    return line.split(/;|&&|\|\||\|&?|&|\$\(|`|\(|\)|\{|\}/).map(function (s) { return s.trim() }).filter(function (s) { return s !== "" })
}

// A command's words, with quotes taken off and /usr/bin/sudo or \sudo read as sudo
function wordsOf(command) {
    return command.split(/\s+/).filter(function (w) { return w !== "" }).map(function (w) { return w.replace(/^["']+|["']+$/g, "") })
}
function bare(word) { return word.replace(/^\\/, "").replace(/^.*\//, "") }
function isAssignment(word) { return /^[A-Za-z_][A-Za-z0-9_]*=/.test(word) }

// The words from the command itself on: past VAR=value, env, time, nohup…
// (and their options)
function unwrap(words) {
    let i = 0, wrapped = false
    while (i < words.length) {
        const w = bare(words[i])
        if (isAssignment(words[i])) { ++i; continue }
        if (WRAPPERS.indexOf(w) >= 0) { wrapped = true; ++i; continue }
        if (wrapped && words[i].charAt(0) === "-") { ++i; continue }
        break
    }
    return words.slice(i)
}

// What a command does, by its own rule: { rule, word } or null. The root
// words look at the command they run, for a sentence that says what it does.
function judge(words) {
    words = unwrap(words)
    if (words.length === 0) return null
    const first = bare(words[0])
    const rest = words.slice(1)

    if (ROOT.indexOf(first) >= 0) {
        let inner = []
        if (first === "su") {
            // su -c "command": the command is in one word (or quoted, several)
            const c = rest.indexOf("-c")
            if (c >= 0) inner = rest.slice(c + 1)
        } else {
            let i = 0
            while (i < rest.length && rest[i].charAt(0) === "-") {
                if (ROOT_VALUE.indexOf(rest[i]) >= 0) ++i      // its value follows
                ++i
            }
            inner = rest.slice(i)
        }
        const under = judge(inner)
        // A worse rule for what it runs wins (sudo rm -rf / is about rm)
        if (under && under.rule !== "root" && under.rule.indexOf("root") !== 0) return under
        return { rule: rootRule(unwrap(inner)), word: first }
    }

    // rm -rf at everything, home or the system
    if (first === "rm") {
        const flags = rest.filter(function (w) { return w.charAt(0) === "-" && w !== "-" && w !== "--" })
        const recursive = flags.some(function (f) { return /^-[a-zA-Z]*[rR]/.test(f) || f === "--recursive" })
        const force = flags.some(function (f) { return /^-[a-zA-Z]*f/.test(f) || f === "--force" })
        const targets = rest.filter(function (w) { return w.charAt(0) !== "-" })
        if (recursive && force && targets.some(function (w) { return BROAD.test(w) })) return { rule: "rm" }
        if (flags.indexOf("--no-preserve-root") >= 0) return { rule: "rm" }
    }
    // Making a file system, or dd onto a disk
    if (/^mkfs(\.\w+)?$/.test(first) || first === "mke2fs" || first === "wipefs") return { rule: "disk" }
    if (first === "dd" && rest.some(function (w) { return /^of=\/dev\//.test(w) })) return { rule: "disk" }
    // chmod -R 777
    if (first === "chmod") {
        const recursive = rest.some(function (w) { return /^-[a-zA-Z]*R/.test(w) || w === "--recursive" })
        const open = rest.some(function (w) { return /^0?777$/.test(w) || /^(a|ugo)?\+rwx$/.test(w) })
        if (recursive && open) return { rule: "chmod" }
    }
    return null
}

// What a command run as root does, in a few words
function rootRule(words) {
    if (words.length === 0) return "root"
    const first = bare(words[0])
    const sub = words.slice(1).filter(function (w) { return w.charAt(0) !== "-" })[0] || ""
    if (PACKAGES.indexOf(first) >= 0) {
        if (REMOVES.indexOf(sub) >= 0) return "rootRemoves"
        if (INSTALLS.indexOf(sub) >= 0) return "rootInstalls"
    }
    if (first === "dpkg") {
        if (words.some(function (w) { return /^-(r|P)$/.test(w) || w === "--remove" || w === "--purge" })) return "rootRemoves"
        if (words.some(function (w) { return w === "-i" || w === "--install" })) return "rootInstalls"
    }
    if (first === "rm" || first === "rmdir" || first === "shred" || first === "unlink") return "rootDeletes"
    if (first === "chmod" || first === "chown" || first === "chgrp") return "rootOwners"
    if (first === "tee") return "rootWrites"
    return "root"
}

// The most serious reason for one line, or null
function lookAt(line) {
    const text = line.trim()
    if (text === "" || text.charAt(0) === "#") return null      // a comment runs nothing
    let best = null
    function consider(found) {
        if (found && (!best || weightOf(found.rule) > weightOf(best.rule))) best = found
    }
    if (FORK_BOMB.test(text)) consider({ rule: "fork" })
    if (DISK_REDIRECT.test(text)) consider({ rule: "disk" })
    if (PIPED.test(text) || INSIDE.test(text)) consider({ rule: "piped" })
    commandsIn(text).forEach(function (c) { consider(judge(wordsOf(c))) })
    return best
}
function weightOf(rule) { return rule.indexOf("root") === 0 ? WEIGHT.root : (WEIGHT[rule] || 0) }

// ---- what the card shows -------------------------------------------------------------------
function check(text, inFullScreenProgram, tr) {
    const say = tr || function (s) { return s }
    const none = { ask: false, lines: [], why: [], count: 0, first: 1, risky: 0 }
    if (inFullScreenProgram || !text) return none
    const raw = String(text).split(/\r\n|\r|\n/)
    // (the newline at the end isn't a line of its own)
    while (raw.length > 1 && raw[raw.length - 1].trim() === "") raw.pop()
    const lines = [], why = []
    let count = 0, first = 0
    for (let i = 0; i < raw.length; ++i) {
        const n = i + 1
        const found = lookAt(raw[i])
        if (raw[i].trim() !== "") { ++count; if (first === 0) first = n }
        lines.push({ n: n, text: raw[i], warn: !!found })
        if (found)
            why.push({ n: n, tag: say(SAY.tag).replace("%1", n), text: say(SAY[found.rule]).replace("%1", found.word || "") })
    }
    return { ask: count > 1 || why.length > 0, lines: lines, why: why, count: count, first: first || 1, risky: why.length }
}
