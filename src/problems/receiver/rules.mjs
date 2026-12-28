// SPDX-License-Identifier: GPL-3.0-or-later
// The receiver's rules, with no server around them: what a report may hold, the limits,
// groups, states, numbers, delete keys and the 90-day rule. Both coats use this file:
// receiver.mjs (any computer with Node) and worker.js (Cloudflare's Workers). It needs
// nothing but the Web Crypto that both have built in, so it imports nothing.

export const MINUTE = 60_000
export const HOUR = 60 * MINUTE
export const DAY = 24 * HOUR

// The rules, in one place.
export const LIMITS = Object.freeze({
  reportBytes: 64 * 1024,  // a report body; larger gets 413
  smallBytes: 8 * 1024,    // a status request or a form on the reading page
  textChars: 60_000,
  frames: 32,
  frameChars: 200,
  statusNumbers: 50,
  reportsPerHour: 20,      // per hashed address
  statusPerHour: 120,      // status questions, per hashed address
  keepDays: 90,
  maxReports: 10_000,      // refuse new reports before the disk fills up
  // The Node coat's own sign-in (on Cloudflare, Access signs the reader in):
  failedSignIns: 10,       // from one address, within failWindow
  failedSignInsAll: 50,    // from everywhere together, within failWindow
  failWindow: 15 * MINUTE,
  session: 12 * HOUR,
  codeStep: 5 * MINUTE,    // time to type the 6-digit code after the password
})

// An answer that isn't a success, with the words to show.
export class HttpError extends Error {
  constructor(status, message) { super(message); this.status = status }
}

// ---------- Small helpers ----------

const enc = new TextEncoder()
export const isObject = v => v !== null && typeof v === 'object' && !Array.isArray(v)
export const unknownKey = (obj, allowed) => Object.keys(obj).find(k => !allowed.includes(k))
export const toMinute = ms => new Date(ms).toISOString().slice(0, 16) + 'Z' // "2026-12-21T14:05Z"
export const randomBytes = n => crypto.getRandomValues(new Uint8Array(n))
export const hex = bytes => Array.from(new Uint8Array(bytes), b => b.toString(16).padStart(2, '0')).join('')
export function b64url(bytes) {
  let s = ''
  for (const b of new Uint8Array(bytes)) s += String.fromCharCode(b)
  return btoa(s).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '')
}
export function fromB64url(text) {
  const s = atob(String(text).replace(/-/g, '+').replace(/_/g, '/'))
  return Uint8Array.from(s, c => c.charCodeAt(0))
}
export const sha256Hex = async text => hex(await crypto.subtle.digest('SHA-256', enc.encode(text)))

// Compares two texts in a time that doesn't depend on where they differ.
export function sameText(a, b) {
  a = String(a); b = String(b)
  if (a.length !== b.length) return false
  let diff = 0
  for (let i = 0; i < a.length; i++) diff |= a.charCodeAt(i) ^ b.charCodeAt(i)
  return diff === 0
}

// ---------- Bodies ----------

export const isJsonType = type => /^application\/json\s*(;|$)/i.test(type ?? '')
export const isFormType = type => /^application\/x-www-form-urlencoded\s*(;|$)/i.test(type ?? '')
export const wrongType = () => new HttpError(415, 'send application/json')
export const tooLarge = () => new HttpError(413, 'the body is too large')

// Bytes as UTF-8 text, or null when they aren't proper UTF-8.
export function utf8(bytes) {
  try { return new TextDecoder('utf-8', { fatal: true }).decode(bytes) } catch { return null }
}

export function parseJson(text) {
  try { if (typeof text === 'string') return JSON.parse(text) } catch { /* below */ }
  throw new HttpError(400, 'the body is not valid JSON')
}

// What a coat read from a request, checked in the order the Node coat always did:
// the type first, then the size, then the JSON. got: { type, tooLarge, text }.
export function jsonFrom(got) {
  if (!isJsonType(got.type)) throw wrongType()
  if (got.tooLarge) throw tooLarge()
  return parseJson(got.text)
}

// ---------- Checking a report ----------

const FIELDS = ['format', 'kind', 'sentBy', 'consent', 'app', 'problemKind', 'signal', 'frames', 'zirah', 'arch', 'text', 'check']
export const KINDS = ['crash', 'problem', 'check']
export const PROBLEM_KINDS = ['doesnt-work', 'looks-wrong', 'too-slow', 'closed-or-froze', 'idea']
const SIGNALS = ['SIGQUIT', 'SIGILL', 'SIGTRAP', 'SIGABRT', 'SIGBUS', 'SIGFPE', 'SIGKILL', 'SIGSEGV', 'SIGXCPU', 'SIGXFSZ', 'SIGSYS']
const OTHER_SIGNAL = /^signal ([1-9]|[1-5][0-9]|6[0-4])$/ // what Zirah sends for a signal it has no name for
export const NUMBER_RE = /^R-[0-9A-HJKMNP-TV-Z]{5}$/ // Crockford base32 without I L O U
export const VERSION_RE = /^[0-9A-Za-z][0-9A-Za-z.+~:_-]{0,63}$/
const APP_ID_RE = /^[A-Za-z0-9][A-Za-z0-9._+-]{0,199}$/ // org.zirah.Paint, or a program's file name
const DATE_TIME_RE = /^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}(:\d{2}(\.\d{1,9})?)?(Z|[+-]\d{2}:\d{2})?$/
const CONTROL = /[\u0000-\u001f\u007f]/

// A one-line text: right length, proper Unicode, no control characters.
const oneLine = (v, min, max) =>
  typeof v === 'string' && v.length >= min && v.length <= max && v.isWellFormed() && !CONTROL.test(v)

// ---------- A check of a computer (Zirah Doctor's "Will Zirah work on this computer?") ----------
// Run from the install stick, before installing; it goes only with the report window's Send.
// With the second tick ("list": true) it also asks for one row on the public list at
// zirah.org, which the reader looks at first (rows below).

export const CHECK_APP = 'org.zirah.Doctor'
export const CHECK_PARTS = Object.freeze(['wifi', 'bluetooth', 'speakers', 'mic', 'camera', 'graphics', 'touchpad', 'keys',
  'sleep', 'battery', 'fingerprint', 'disk', 'secureboot', 'printers'])
export const VERDICTS = Object.freeze(['works', 'step', 'notyet', 'nothere', 'untried'])
export const STEP_RE = /^[a-z0-9:+._-]{1,40}$/ // addon:nvidia, bitlocker, raid-ahci, radio-on
// The computer's one-line facts and their longest; gpu is a list of at most 3 names of up to 80
export const COMPUTER = Object.freeze({ maker: 80, model: 80, cpu: 80, memory: 40, wifi: 80, chassis: 40 })
// What may be on the public list: one line, and no marks that turn text around or hide in it
const HIDDEN = /[\u0080-\u009f\u00ad\u061c\u180e\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff\ufff9-\ufffb]/
const shownLine = (v, min, max) => oneLine(v, min, max) && !HIDDEN.test(v)

// What is wrong with a body's "check" object, or null.
function checkCheck(c) {
  if (!isObject(c)) return 'check must be an object'
  const extra = unknownKey(c, ['computer', 'parts', 'steps', 'list'])
  if (extra !== undefined) return `unknown field in check: "${extra.slice(0, 40)}"`
  const pc = c.computer
  if (!isObject(pc)) return 'check.computer must be an object'
  if (unknownKey(pc, [...Object.keys(COMPUTER), 'gpu']) !== undefined) return 'unknown field in check.computer'
  for (const [name, most] of Object.entries(COMPUTER)) {
    if (pc[name] !== undefined && !shownLine(pc[name], 0, most)) return `check.computer.${name} must be one line of up to ${most} characters`
  }
  if (pc.gpu !== undefined && (!Array.isArray(pc.gpu) || pc.gpu.length > 3 || !pc.gpu.every(g => shownLine(g, 1, 80)))) {
    return 'check.computer.gpu must be at most 3 one-line names of up to 80 characters'
  }
  if (!isObject(c.parts) || Object.keys(c.parts).length === 0) return 'check.parts must give at least one part'
  const odd = unknownKey(c.parts, CHECK_PARTS)
  if (odd !== undefined) return `check.parts has no part "${odd.slice(0, 40)}"`
  if (!Object.values(c.parts).every(v => VERDICTS.includes(v))) return `each of check.parts must be one of ${VERDICTS.join(', ')}`
  if (!Array.isArray(c.steps) || c.steps.length > CHECK_PARTS.length || !c.steps.every(s => typeof s === 'string' && STEP_RE.test(s))) {
    return 'check.steps must be at most 14 steps like "addon:nvidia"'
  }
  if (typeof c.list !== 'boolean') return 'check.list must be true or false'
  return null
}

// Returns what is wrong with a report body, or null when it is fine.
export function checkReport(b) {
  if (!isObject(b)) return 'the body must be a JSON object'
  const extra = unknownKey(b, FIELDS)
  if (extra !== undefined) return `unknown field "${extra.slice(0, 40)}"`
  if (b.format !== 1) return 'format must be 1'
  if (!KINDS.includes(b.kind)) return 'kind must be "crash", "problem" or "check"'
  if (!['person', 'itself'].includes(b.sentBy)) return 'sentBy must be "person" or "itself"'
  // A check goes only with the person's Send, never by itself
  if (b.kind === 'check' && (b.sentBy !== 'person' || b.consent !== undefined)) return 'a check is sent only by the person'
  if (b.sentBy === 'itself' || b.consent !== undefined) {
    const c = b.consent
    if (!isObject(c)) return 'consent is needed when sentBy is "itself"'
    if (unknownKey(c, ['since', 'words']) !== undefined) return 'unknown field in consent'
    if (typeof c.since !== 'string' || !DATE_TIME_RE.test(c.since) || Number.isNaN(Date.parse(c.since))) return 'consent.since must be an ISO date-time'
    if (!Number.isSafeInteger(c.words) || c.words < 1) return 'consent.words must be a whole number, at least 1'
  }
  const a = b.app
  if (!isObject(a)) return 'app must be an object'
  if (unknownKey(a, ['id', 'name', 'version']) !== undefined) return 'unknown field in app'
  if (!oneLine(a.id, 1, 200) || !APP_ID_RE.test(a.id)) return 'app.id must look like org.zirah.Paint'
  if (!oneLine(a.name, 1, 100)) return 'app.name must be 1 to 100 characters'
  if (a.version !== '' && (typeof a.version !== 'string' || !VERSION_RE.test(a.version))) return 'app.version must be a version, or "" when unknown'
  if (b.kind === 'problem') {
    if (!PROBLEM_KINDS.includes(b.problemKind)) return `problemKind must be one of ${PROBLEM_KINDS.join(', ')}`
    if (b.signal !== undefined) return 'signal is only for crashes'
  } else if (b.kind === 'check') {
    if (a.id !== CHECK_APP) return `app.id must be ${CHECK_APP} for a check`
    for (const name of ['problemKind', 'signal', 'frames']) if (b[name] !== undefined) return `${name} is not for a check`
    const wrong = checkCheck(b.check)
    if (wrong) return wrong
  } else {
    if (b.problemKind !== undefined) return 'problemKind is only for problems'
    if (b.signal !== undefined && !SIGNALS.includes(b.signal) && !OTHER_SIGNAL.test(b.signal)) return 'signal is not a crash signal'
  }
  if (b.kind !== 'check' && b.check !== undefined) return 'check is only for a check of a computer'
  if (b.frames !== undefined && (!Array.isArray(b.frames) || b.frames.length > LIMITS.frames ||
      !b.frames.every(f => oneLine(f, 0, LIMITS.frameChars)))) return 'frames must be at most 32 one-line strings of up to 200 characters'
  if (typeof b.zirah !== 'string' || !VERSION_RE.test(b.zirah)) return 'zirah must be a version like 0.9.6'
  if (!['arm64', 'x86-64'].includes(b.arch)) return 'arch must be "arm64" or "x86-64"'
  if (typeof b.text !== 'string' || b.text.length < 1 || b.text.length > LIMITS.textChars ||
      !b.text.isWellFormed() || b.text.includes('\u0000')) return 'text must be 1 to 60000 characters'
  return null
}

// Same app + signal + first 3 frames (crashes), same app + problem kind, or (a check) the
// same maker and model, however they're spelt in capitals and spaces → same group.
const plain = text => String(text ?? '').toLowerCase().replace(/\s+/g, ' ').trim()
export async function groupOf(r) {
  const parts = r.kind === 'crash' ? ['crash', r.app.id, r.signal ?? '', ...(r.frames ?? []).slice(0, 3)]
    : r.kind === 'check' ? ['check', plain(r.check?.computer?.maker), plain(r.check?.computer?.model)]
      : ['problem', r.app.id, r.problemKind]
  return (await sha256Hex(JSON.stringify(parts))).slice(0, 16)
}

// ---------- The public list of computers (GET /v1/computers, shown on zirah.org) ----------
//
// A check sent with the second tick adds one row, kept apart from the reports (never in
// their text) and holding nothing but this. It waits until the reader shows it or leaves
// it out. A row that isn't shown goes when its report goes (deleted with its key, by the
// reader, or after 90 days). A shown row stays until it is removed with the report's key,
// even after the report itself is gone: so the row keeps the key's hash.

export const ROW_STATES = ['waiting', 'shown', 'left-out']
export const LIST = Object.freeze({
  rows: 2000,                  // the most the list gives at once
  origin: 'https://zirah.org', // the only page that may read it (website/computers.html)
  maxAge: 300,                 // seconds a browser may keep it
})
// Only for GET /v1/computers: nothing else the receiver answers has CORS
export const LIST_HEADERS = Object.freeze({
  'Cache-Control': `public, max-age=${LIST.maxAge}`,
  'Access-Control-Allow-Origin': LIST.origin,
})

// Does this (checked) body ask for a row on the list?
export const wantsRow = body => body.kind === 'check' && body.check?.list === true

// The row: the month it came, the computer's maker, model and chips, Zirah's version, what worked.
export function listRow(number, nowMs, body, keyHash) {
  const pc = body.check.computer
  return {
    number, state: 'waiting', made: toMinute(nowMs).slice(0, 7),
    maker: pc.maker ?? '', model: pc.model ?? '', cpu: pc.cpu ?? '', gpu: [...(pc.gpu ?? [])], wifi: pc.wifi ?? '',
    zirah: body.zirah, arch: body.arch, parts: { ...body.check.parts }, keyHash,
  }
}

// What the list shows of a row: never its number, its state or the key's hash.
export const publicRow = ({ made, maker, model, cpu, gpu, wifi, zirah, arch, parts }) => ({ made, maker, model, cpu, gpu, wifi, zirah, arch, parts })

// Newest month first; within a month by number, the same in both coats.
export const rowsNewestFirst = (a, b) => b.made.localeCompare(a.made) || a.number.localeCompare(b.number)

// The answer of GET /v1/computers, from all rows (the shown ones go, newest first).
export function computersFile(rows) {
  const shown = [...rows].filter(r => r.state === 'shown').sort(rowsNewestFirst).slice(0, LIST.rows)
  return { format: 1, computers: shown.map(publicRow) }
}

// Show / Leave out, from the reading page: the row's new state. Throws HttpError(400).
export function planRowAction(form) {
  const what = form.get('do')
  if (what === 'show') return 'shown'
  if (what === 'leave-out') return 'left-out'
  throw new HttpError(400, 'Unknown action.')
}

// When a report goes, does its row stay? Only a shown one, and only when it wasn't its key
// that removed it (the key removes both).
export const rowStays = (row, byKey) => !byKey && row?.state === 'shown'

// ---------- Numbers, keys, the stored report ----------

const CROCKFORD = '0123456789ABCDEFGHJKMNPQRSTVWXYZ'

// A new report number nobody has yet; taken(number) says whether one is in use.
export function newNumber(taken) {
  for (;;) {
    let number = 'R-'
    for (const b of randomBytes(5)) number += CROCKFORD[b & 31] // 256 is a multiple of 32: every letter as likely
    if (!taken(number)) return number
  }
}

// The delete key goes back to the sender once; only its SHA-256 is kept.
export const newKey = () => b64url(randomBytes(32)) // 43 characters
export const hashKey = key => sha256Hex(key)
export const keyFromHeader = header => /^Key ([A-Za-z0-9_-]{1,100})$/.exec(header ?? '')?.[1] ?? ''

// Compared against when the number is unknown, so a wrong number takes as long as a wrong key.
const NO_REPORT = 'f'.repeat(64)

// Does the given key belong to a report with this keyHash? Always hashes and compares, so
// that a wrong key, a missing key and an unknown number all take the same time.
export async function keyMatches(given, keyHash) {
  const match = sameText(await hashKey(given), keyHash ?? NO_REPORT)
  return match && Boolean(given) && Boolean(keyHash)
}

// The report as it is kept: what the computer sent, and what the receiver adds.
export const makeRecord = (number, nowMs, body, keyHash, group) => ({
  number, received: toMinute(nowMs), ...body, keyHash, group, state: 'sent', fixedIn: null,
})

// ---------- Status questions ----------

// Returns what is wrong with a status question, or null when it is fine.
export function checkStatusAsk(body) {
  if (!isObject(body) || unknownKey(body, ['numbers']) !== undefined || !Array.isArray(body.numbers)) return 'send {"numbers":[…]}'
  if (body.numbers.length > LIMITS.statusNumbers) return 'at most 50 numbers at a time'
  if (!body.numbers.every(n => typeof n === 'string' && NUMBER_RE.test(n))) return 'numbers look like R-7K3F2'
  return null
}

// What a Zirah computer is told about one of its reports (undefined: there is none).
export const statusOf = r => r ? { state: r.state, fixedIn: r.fixedIn } : { state: 'gone' }

// ---------- The 90-day rule ----------

const KEEP = LIMITS.keepDays * DAY

// Received more than 90 days ago (or with an unreadable date): to be deleted.
export const isExpired = (received, nowMs) => !(Date.parse(received) >= nowMs - KEEP)

// The oldest "received" that is still kept, as text: everything that sorts before it has
// expired. (Received times are to the minute, so this is the cut-off rounded up.)
export const oldestKept = nowMs => toMinute(Math.ceil((nowMs - KEEP) / MINUTE) * MINUTE)

// When a report received then is surely expired: 90 days and a minute later.
export const expiresAt = received => Date.parse(received) + KEEP + MINUTE

// ---------- States and the reader's actions ----------

export const STATES = ['sent', 'read', 'fixed']

// The action a reading-page form asks for. form: anything with get(name), such as
// URLSearchParams. Throws HttpError(400) for a form that isn't right.
export function planAction(form) {
  const what = form.get('do')
  if (what === 'delete') {
    if (form.get('sure') !== 'yes') throw new HttpError(400, 'Tick “Yes, delete” first.')
    return { what }
  }
  if (what === 'fixed') {
    const version = (form.get('version') ?? '').trim()
    if (!VERSION_RE.test(version)) throw new HttpError(400, 'Write the version it is fixed in, like 0.9.7.')
    return { what, version }
  }
  if (what === 'read') return { what }
  throw new HttpError(400, 'Unknown action.')
}

// What a planned action does to the reports it is for: { remove: true }, or the new state
// for those whose state is onlyFrom (null: every one).
// "Mark read" on a whole group leaves read and fixed reports alone; on one report it also undoes "fixed".
export function changeFor(plan, single) {
  if (plan.what === 'delete') return { remove: true }
  if (plan.what === 'fixed') return { state: 'fixed', fixedIn: plan.version, onlyFrom: null }
  return { state: 'read', fixedIn: null, onlyFrom: single ? null : 'sent' }
}

// Applies a change (not a removal) to one report; says whether it changed.
export function applyChange(r, change) {
  if (change.onlyFrom && r.state !== change.onlyFrom) return false
  r.state = change.state
  r.fixedIn = change.fixedIn
  return true
}

// ---------- Download: reports as one file for the reader ----------

export const DOWNLOAD = Object.freeze({
  bytes: 16 * 1024 * 1024, // one file at most (a Durable Object's answer must stay under 32 MiB)
  picks: 500,              // groups and reports ticked at once (a list shows at most 500 groups)
})

// What the reader asked for: ?all=1, or ?g=<group>&g=…&r=<number>&r=…
// Gives { all, groups, reports }, or null when nothing (or too much, or something odd) was picked.
export function pickedFrom(params) {
  if (params.get('all') === '1') return { all: true, groups: [], reports: [] }
  const groups = [...new Set(params.getAll('g'))], reports = [...new Set(params.getAll('r'))]
  if (!groups.length && !reports.length) return null
  if (groups.length + reports.length > DOWNLOAD.picks) return null
  if (!groups.every(g => /^[0-9a-f]{16}$/.test(g)) || !reports.every(n => NUMBER_RE.test(n))) return null
  return { all: false, groups, reports }
}

// A kept report as the reader gets it: everything the computer sent, and where it stands,
// without what only the receiver needs (the hash of the delete key).
export const forReader = ({ keyHash, ...r }) => r

// The file: reports newest first, as many as fit in DOWNLOAD.bytes; leftOut counts the rest.
// reports: kept reports (as forReader gives them), newest first; now: an ISO time.
export function downloadFile(reports, { now, picked, limit = DOWNLOAD.bytes }) {
  const kept = []
  let size = 0, leftOut = 0
  for (const r of reports) {
    const bytes = new TextEncoder().encode(JSON.stringify(r)).length + 4
    if (size + bytes > limit) { leftOut++; continue }
    kept.push(r)
    size += bytes
  }
  const file = {
    zirahReports: 1, downloaded: now, picked: picked.all ? 'all' : { groups: picked.groups, reports: picked.reports },
    count: kept.length, leftOut, reports: kept,
  }
  const stamp = String(now).slice(0, 16).replace('T', '-').replace(':', '')
  return { name: `zirah-reports-${stamp}.json`, text: JSON.stringify(file, null, 1) + '\n', count: kept.length, leftOut }
}

// ---------- Groups for the reading page ----------

export const newestFirst = (a, b) => b.received.localeCompare(a.received) || a.number.localeCompare(b.number)

// All reports in groups, newest group first. A group shows its newest report's app.
export function buildGroups(reports) {
  const groups = new Map()
  for (const r of reports) {
    let g = groups.get(r.group)
    if (!g) groups.set(r.group, g = { id: r.group, count: 0, counts: { sent: 0, read: 0, fixed: 0 }, newest: '', sample: r })
    g.count++
    g.counts[r.state]++
    if (r.received > g.newest) { g.newest = r.received; g.sample = r }
  }
  return [...groups.values()].sort((a, b) => b.newest.localeCompare(a.newest))
}

// What the groups page shows: the apps to pick from (newest first), and the groups that
// match the filters, at most `limit` of them (`hidden` says how many more match).
export function groupsView(groups, { app = '', state = '', limit = Infinity } = {}) {
  const apps = new Map()
  for (const g of groups) if (!apps.has(g.sample.app.id)) apps.set(g.sample.app.id, g.sample.app.name)
  const matching = groups.filter(g => (!app || g.sample.app.id === app) && (!STATES.includes(state) || g.counts[state] > 0))
  return { apps: [...apps], shown: matching.slice(0, limit), hidden: Math.max(0, matching.length - limit) }
}

// ---------- Flood limits without keeping addresses ----------

// All of one home's IPv6 addresses (a /64) count as one, as at the meeting point
// (src/friend/meeting/meeting.js); an IPv4 address counts as itself.
export function oneHome(address) {
  address = String(address ?? '')
  if (!address.includes(':')) return address
  if (/^::ffff:[0-9.]+$/i.test(address)) return address.slice(7)
  const [front, back] = address.split('%')[0].split('::'), a = front ? front.split(':') : []
  if (back !== undefined) { const b = back ? back.split(':') : []; while (a.length + b.length < 8) a.push('0'); a.push(...b) }
  return a.slice(0, 4).map(x => (parseInt(x, 16) || 0).toString(16)).join(':') + '::'
}

// Turns an address into HMAC(salt, address). The salt is random, can't be read back out
// (the key isn't extractable), lives only in memory and is replaced after an hour.
export function makeAddressCoder(now) {
  let key, since, salts = 0
  const rotate = () => {
    key = crypto.subtle.importKey('raw', randomBytes(32), { name: 'HMAC', hash: 'SHA-256' }, false, ['sign'])
    since = now()
    salts++
  }
  rotate()
  return {
    async code(address) {
      if (now() - since >= HOUR) rotate()
      return b64url(await crypto.subtle.sign('HMAC', await key, enc.encode(String(address))))
    },
    rotate,
    get salts() { return salts }, // how many salts so far: a new one means new codes
  }
}

// At most `most` takes per coded address until the salt changes; a new salt drops all counts.
export function makeFloodCounter(now, most) {
  const coder = makeAddressCoder(now)
  let salt = coder.salts, counts = new Map()
  const fresh = () => { if (coder.salts !== salt) { salt = coder.salts; counts = new Map() } }
  return {
    async take(address) {
      const code = await coder.code(address) // rotates the salt after an hour
      fresh()
      const used = counts.get(code) ?? 0
      if (used >= most) return false
      counts.set(code, used + 1)
      return true
    },
    rotate() { coder.rotate(); fresh() },
    get size() { return counts.size },
  }
}
