#!/usr/bin/env node
// Zirah problem-report receiver (https://reports.zirah.org).
//
// Zirah computers send cleaned bug and crash reports here, only after the person
// said yes. Each report is kept as one JSON file for 90 days. The sender can ask
// for a report's state and delete it with its key. The project owner reads the
// reports on a private page behind a password and a 6-digit code.
// No IP addresses are kept, nothing is logged per request. Built-in modules only.
//
//   node receiver.mjs          run the server
//   node receiver.mjs setup    make config.json (password + sign-in code secret)

import http from 'node:http'
import crypto from 'node:crypto'
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const HERE = path.dirname(fileURLToPath(import.meta.url))
const MINUTE = 60_000
const HOUR = 60 * MINUTE
const DAY = 24 * HOUR

// The rules, in one place.
const LIMITS = {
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
  failedSignIns: 10,       // from one address, within failWindow
  failedSignInsAll: 50,    // from everywhere together, within failWindow
  failWindow: 15 * MINUTE,
  session: 12 * HOUR,
  codeStep: 5 * MINUTE,    // time to type the 6-digit code after the password
}

// ---------- Settings ----------

export const DEFAULTS = {
  port: 8080,
  dataDir: './data',
  readerPasswordHash: '',
  totpSecret: '',
  publicUrl: 'https://reports.zirah.org',
  trustProxy: false,
}

// Environment variables that override config.json. PORT is what most hosts set.
const ENV = {
  port: 'PORT',
  dataDir: 'REPORTS_DATA_DIR',
  readerPasswordHash: 'REPORTS_PASSWORD_HASH',
  totpSecret: 'REPORTS_TOTP_SECRET',
  publicUrl: 'REPORTS_PUBLIC_URL',
  trustProxy: 'REPORTS_TRUST_PROXY',
}

// Reads config.json (when there is one), then lets environment variables override it.
// A relative dataDir is taken from the folder config.json is in.
export function loadConfig(file = path.join(HERE, 'config.json'), env = process.env) {
  const saved = fs.existsSync(file) ? JSON.parse(fs.readFileSync(file, 'utf8')) : {}
  const cfg = { ...DEFAULTS, ...saved }
  for (const [key, name] of Object.entries(ENV)) if (env[name]) cfg[key] = env[name]
  cfg.port = Number(cfg.port)
  cfg.trustProxy = [true, 'true', '1', 'yes'].includes(cfg.trustProxy)
  cfg.dataDir = path.resolve(path.dirname(file), cfg.dataDir)
  return cfg
}

// ---------- Small helpers ----------

class HttpError extends Error {
  constructor(status, message) { super(message); this.status = status }
}
const randomId = () => crypto.randomBytes(32).toString('base64url') // 43 characters
const sha256 = text => crypto.createHash('sha256').update(text).digest('hex')
const hmac = (key, text) => crypto.createHmac('sha256', key).update(text).digest('base64url')
const isObject = v => v !== null && typeof v === 'object' && !Array.isArray(v)
const unknownKey = (obj, allowed) => Object.keys(obj).find(k => !allowed.includes(k))
const toMinute = ms => new Date(ms).toISOString().slice(0, 16) + 'Z' // "2026-12-21T14:05Z"

// Compares two secrets without showing, by timing, how much of them matched.
function safeEqual(a, b) {
  const x = Buffer.from(String(a)), y = Buffer.from(String(b))
  return x.length === y.length && crypto.timingSafeEqual(x, y)
}

// ---------- Passwords and 6-digit codes ----------

const SCRYPT = { N: 1 << 15, r: 8, p: 1, maxmem: 128 * 1024 * 1024 }

// Stored as "scrypt$N$r$p$salt$hash", so the cost can be raised later.
export function hashPassword(password) {
  const salt = crypto.randomBytes(16)
  const hash = crypto.scryptSync(password, salt, 32, SCRYPT)
  return ['scrypt', SCRYPT.N, SCRYPT.r, SCRYPT.p, salt.toString('base64'), hash.toString('base64')].join('$')
}

export function verifyPassword(password, stored) {
  const [kind, N, r, p, salt, hash] = String(stored).split('$')
  const want = Buffer.from(hash ?? '', 'base64')
  if (kind !== 'scrypt' || want.length !== 32) return Promise.resolve(false)
  return new Promise(resolve => {
    crypto.scrypt(String(password), Buffer.from(salt, 'base64'), 32, { N: +N, r: +r, p: +p, maxmem: SCRYPT.maxmem },
      (err, got) => resolve(!err && crypto.timingSafeEqual(got, want)))
  })
}

const B32 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567'

export function base32Encode(bytes) {
  let bits = 0, value = 0, out = ''
  for (const byte of bytes) {
    value = ((value << 8) | byte) & 0xffff
    bits += 8
    while (bits >= 5) { out += B32[(value >>> (bits - 5)) & 31]; bits -= 5 }
  }
  return bits ? out + B32[(value << (5 - bits)) & 31] : out
}

export function base32Decode(text) {
  let bits = 0, value = 0
  const out = []
  for (const ch of String(text).toUpperCase().replace(/[\s=-]/g, '')) {
    const i = B32.indexOf(ch)
    if (i < 0) throw new Error('not base32')
    value = ((value << 5) | i) & 0xffff
    bits += 5
    if (bits >= 8) { out.push((value >>> (bits - 8)) & 255); bits -= 8 }
  }
  return Buffer.from(out)
}

// RFC 6238 code for one 30-second step (HMAC-SHA-1, 6 digits).
function totpAt(secret, step) {
  const counter = Buffer.alloc(8)
  counter.writeBigUInt64BE(BigInt(step))
  const mac = crypto.createHmac('sha1', base32Decode(secret)).update(counter).digest()
  const at = mac[mac.length - 1] & 15
  return String((mac.readUInt32BE(at) & 0x7fffffff) % 1_000_000).padStart(6, '0')
}
export const totp = (secret, timeMs) => totpAt(secret, Math.floor(timeMs / 30_000))

// Returns the step the code belongs to (now, one before or one after), or null.
function matchTotp(secret, code, timeMs) {
  const now = Math.floor(timeMs / 30_000)
  for (const step of [now - 1, now, now + 1]) if (safeEqual(totpAt(secret, step), code)) return step
  return null
}

export function otpauthUri(secret, publicUrl) {
  let account = 'reader'
  try { account = new URL(publicUrl).host || account } catch { /* keep "reader" */ }
  const label = encodeURIComponent(`Zirah reports:${account}`)
  return `otpauth://totp/${label}?secret=${secret}&issuer=Zirah%20reports&algorithm=SHA1&digits=6&period=30`
}

// ---------- Checking a report ----------

const FIELDS = ['format', 'kind', 'sentBy', 'consent', 'app', 'problemKind', 'signal', 'frames', 'zirah', 'arch', 'text']
const PROBLEM_KINDS = ['doesnt-work', 'looks-wrong', 'too-slow', 'closed-or-froze', 'idea']
const SIGNALS = ['SIGQUIT', 'SIGILL', 'SIGTRAP', 'SIGABRT', 'SIGBUS', 'SIGFPE', 'SIGKILL', 'SIGSEGV', 'SIGXCPU', 'SIGXFSZ', 'SIGSYS']
const OTHER_SIGNAL = /^signal ([1-9]|[1-5][0-9]|6[0-4])$/ // what Zirah sends for a signal it has no name for
const NUMBER_RE = /^R-[0-9A-HJKMNP-TV-Z]{5}$/ // Crockford base32 without I L O U
const VERSION_RE = /^[0-9A-Za-z][0-9A-Za-z.+~:_-]{0,63}$/
const APP_ID_RE = /^[A-Za-z0-9][A-Za-z0-9._+-]{0,199}$/ // org.zirah.Paint, or a program's file name
const DATE_TIME_RE = /^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}(:\d{2}(\.\d{1,9})?)?(Z|[+-]\d{2}:\d{2})?$/
const CONTROL = /[\u0000-\u001f\u007f]/

// A one-line text: right length, proper Unicode, no control characters.
const oneLine = (v, min, max) =>
  typeof v === 'string' && v.length >= min && v.length <= max && v.isWellFormed() && !CONTROL.test(v)

// Returns what is wrong with a report body, or null when it is fine.
export function checkReport(b) {
  if (!isObject(b)) return 'the body must be a JSON object'
  const extra = unknownKey(b, FIELDS)
  if (extra !== undefined) return `unknown field "${extra.slice(0, 40)}"`
  if (b.format !== 1) return 'format must be 1'
  if (!['crash', 'problem'].includes(b.kind)) return 'kind must be "crash" or "problem"'
  if (!['person', 'itself'].includes(b.sentBy)) return 'sentBy must be "person" or "itself"'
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
  } else {
    if (b.problemKind !== undefined) return 'problemKind is only for problems'
    if (b.signal !== undefined && !SIGNALS.includes(b.signal) && !OTHER_SIGNAL.test(b.signal)) return 'signal is not a crash signal'
  }
  if (b.frames !== undefined && (!Array.isArray(b.frames) || b.frames.length > LIMITS.frames ||
      !b.frames.every(f => oneLine(f, 0, LIMITS.frameChars)))) return 'frames must be at most 32 one-line strings of up to 200 characters'
  if (typeof b.zirah !== 'string' || !VERSION_RE.test(b.zirah)) return 'zirah must be a version like 0.9.6'
  if (!['arm64', 'x86-64'].includes(b.arch)) return 'arch must be "arm64" or "x86-64"'
  if (typeof b.text !== 'string' || b.text.length < 1 || b.text.length > LIMITS.textChars ||
      !b.text.isWellFormed() || b.text.includes('\u0000')) return 'text must be 1 to 60000 characters'
  return null
}

// Same app + signal + first 3 frames (crashes) or same app + problem kind → same group.
function groupOf(r) {
  const parts = r.kind === 'crash'
    ? ['crash', r.app.id, r.signal ?? '', ...(r.frames ?? []).slice(0, 3)]
    : ['problem', r.app.id, r.problemKind]
  return sha256(JSON.stringify(parts)).slice(0, 16)
}

// ---------- Report files ----------

// One JSON file per report in dataDir/reports. An index in memory holds every
// report without its text, which is read from disk only to show one report.
function openStore(dataDir) {
  const dir = path.join(dataDir, 'reports')
  fs.mkdirSync(dir, { recursive: true, mode: 0o700 })
  const fileOf = number => path.join(dir, `${number}.json`)
  const index = new Map()
  const remember = ({ text, ...rest }) => index.set(rest.number, rest)
  for (const name of fs.readdirSync(dir)) {
    if (name.endsWith('.tmp')) { fs.rmSync(path.join(dir, name), { force: true }); continue } // a write cut short
    const number = name.replace(/\.json$/, '')
    if (!NUMBER_RE.test(number) || name !== `${number}.json`) continue
    try {
      const r = JSON.parse(fs.readFileSync(fileOf(number), 'utf8'))
      if (r.number === number) remember(r)
    } catch { console.error(`receiver: skipped an unreadable file, ${name}`) }
  }
  return {
    index,
    read: number => JSON.parse(fs.readFileSync(fileOf(number), 'utf8')),
    write(r) { writeAtomic(fileOf(r.number), JSON.stringify(r, null, 1) + '\n'); remember(r) },
    remove(number) { fs.rmSync(fileOf(number), { force: true }); index.delete(number) },
  }
}

// Writes a temp file next to the target, flushes it, then renames it over the target,
// so a crash never leaves half a file.
function writeAtomic(file, data) {
  const tmp = `${file}.${crypto.randomBytes(6).toString('hex')}.tmp`
  try {
    const fd = fs.openSync(tmp, 'w', 0o600)
    try { fs.writeFileSync(fd, data); fs.fsyncSync(fd) } finally { fs.closeSync(fd) }
    fs.renameSync(tmp, file)
  } catch (err) { fs.rmSync(tmp, { force: true }); throw err }
}

const CROCKFORD = '0123456789ABCDEFGHJKMNPQRSTVWXYZ'
function newNumber(taken) {
  for (;;) {
    let number = 'R-'
    for (let i = 0; i < 5; i++) number += CROCKFORD[crypto.randomInt(32)]
    if (!taken.has(number)) return number
  }
}

// Deletes reports received more than 90 days ago (or with an unreadable date).
function purgeOld(store, now) {
  const cutoff = now() - LIMITS.keepDays * DAY
  let removed = 0
  for (const [number, r] of store.index) {
    if (!(Date.parse(r.received) >= cutoff)) { store.remove(number); removed++ }
  }
  if (removed) console.log(`receiver: removed ${removed} report(s) older than ${LIMITS.keepDays} days`)
  return removed
}

// ---------- Flood limit without keeping addresses ----------
// An address becomes HMAC(salt, address). The salt lives only in memory and is
// replaced every hour, which also drops every count.
function makeRateLimiter(now, most) {
  let salt, since, counts
  const rotate = () => { salt = crypto.randomBytes(32); since = now(); counts = new Map() }
  rotate()
  function take(address) {
    if (now() - since >= HOUR) rotate()
    const code = hmac(salt, address)
    const used = counts.get(code) ?? 0
    if (used >= most) return false
    counts.set(code, used + 1)
    return true
  }
  return { take, rotate }
}

function clientAddress(cfg, req) {
  const forwarded = cfg.trustProxy ? String(req.headers['x-forwarded-for'] ?? '').split(',')[0].trim() : ''
  return (forwarded || req.socket.remoteAddress || '').replace(/^::ffff:/, '')
}

// ---------- Sign-in limits and sessions (memory only) ----------

// At most 10 failed sign-ins (password or code) per 15 minutes from one address, so
// a stranger can't lock the owner out; and 50 from everywhere together, for many
// addresses at once (or a made-up X-Forwarded-For). Addresses are kept only as
// HMACs with a salt that lives in memory.
function makeSignInGuard(now) {
  const salt = crypto.randomBytes(32)
  let all = []
  const byAddress = new Map()
  let queue = Promise.resolve()
  const recent = list => list.filter(t => t > now() - LIMITS.failWindow)
  const waitFor = (list, most) => list.length < most ? 0
    : Math.max(1, Math.ceil((list[list.length - most] + LIMITS.failWindow - now()) / MINUTE))
  const sweep = () => {
    all = recent(all)
    for (const [code, list] of byAddress) {
      const left = recent(list)
      if (left.length) byAddress.set(code, left); else byAddress.delete(code)
    }
  }
  return {
    waitMinutes(address) {
      sweep()
      const mine = byAddress.get(hmac(salt, address)) ?? []
      return Math.max(waitFor(mine, LIMITS.failedSignIns), waitFor(all, LIMITS.failedSignInsAll))
    },
    fail(address) {
      const code = hmac(salt, address)
      all.push(now())
      byAddress.set(code, [...(byAddress.get(code) ?? []), now()])
    },
    sweep,
    // Password checks run one at a time, so a burst of tries can't eat the memory.
    serial(fn) { const run = queue.then(fn); queue = run.catch(() => {}); return run },
  }
}

// stage "code": the password was right, the 6-digit code is next; stage "in": signed in.
function makeSessions(now) {
  const all = new Map()
  return {
    get(id, stage) {
      const s = id ? all.get(id) : null
      if (s && s.expires <= now()) { all.delete(id); return null }
      return s && s.stage === stage ? s : null
    },
    start(stage, ttl) {
      const id = randomId()
      all.set(id, { stage, csrf: randomId(), expires: now() + ttl })
      return id
    },
    end(id) { all.delete(id) },
    csrf(id) { return all.get(id)?.csrf },
    sweep() { for (const [id, s] of all) if (s.expires <= now()) all.delete(id) },
  }
}

// ---------- HTTP plumbing ----------

const SECURITY_HEADERS = {
  'Content-Security-Policy': "default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'",
  'X-Content-Type-Options': 'nosniff',
  'Referrer-Policy': 'no-referrer',
  'Cache-Control': 'no-store',
}

function send(res, status, type, body, headers = {}) {
  res.writeHead(status, { ...SECURITY_HEADERS, 'Content-Type': type, 'Content-Length': Buffer.byteLength(body), ...headers })
  res.end(body)
}
const sendJson = (res, status, obj, headers) => send(res, status, 'application/json; charset=utf-8', JSON.stringify(obj), headers)
const sendHtml = (res, status, page, headers) => send(res, status, 'text/html; charset=utf-8', String(page), headers)
function redirect(res, to, headers = {}) {
  res.writeHead(303, { ...SECURITY_HEADERS, Location: to, 'Content-Length': 0, ...headers })
  res.end()
}

// Reads a body up to `limit` bytes. Says 413 from the Content-Length alone when it
// can, and stops collecting as soon as a streamed body goes over.
function readBody(req, limit) {
  return new Promise((resolve, reject) => {
    if (Number(req.headers['content-length']) > limit) return reject(new HttpError(413, 'the body is too large'))
    const chunks = []
    let size = 0
    const onData = chunk => {
      size += chunk.length
      if (size <= limit) return chunks.push(chunk)
      req.off('data', onData)
      reject(new HttpError(413, 'the body is too large'))
    }
    req.on('data', onData)
    req.on('end', () => resolve(Buffer.concat(chunks)))
    req.on('error', reject)
  })
}

async function readJson(req, limit) {
  if (!/^application\/json\s*(;|$)/i.test(req.headers['content-type'] ?? '')) throw new HttpError(415, 'send application/json')
  const bytes = await readBody(req, limit)
  try { return JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(bytes)) }
  catch { throw new HttpError(400, 'the body is not valid JSON') }
}

// Answers an error. Logs only unexpected ones, and then only the error's kind:
// never an address, a header or anything from a report.
function fail(req, res, err) {
  const status = err instanceof HttpError ? err.status : 500
  if (status === 500) console.error(`receiver: internal error (${err?.code ?? err?.name ?? 'unknown'})`)
  if (res.headersSent) return res.destroy()
  const message = status === 500 ? 'something went wrong on the receiver' : err.message
  const headers = status === 413 ? { Connection: 'close' } : {}
  if (req.url.startsWith('/v1/')) return sendJson(res, status, { error: message }, headers)
  sendHtml(res, status, layout('Problem', html`<div class="card"><p>${message}</p><p><a href="/">Back</a></p></div>`), headers)
}

// ---------- The API Zirah computers use ----------

async function postReport(ctx, req, res) {
  if (!ctx.limiter.take(clientAddress(ctx.cfg, req))) {
    return sendJson(res, 429, { error: 'too many reports from here; try again in an hour' }, { 'Retry-After': '3600' })
  }
  const body = await readJson(req, LIMITS.reportBytes)
  const problem = checkReport(body)
  if (problem) return sendJson(res, 400, { error: problem })
  if (ctx.store.index.size >= LIMITS.maxReports) return sendJson(res, 503, { error: 'the receiver is full; try again later' })
  const number = newNumber(ctx.store.index)
  const key = crypto.randomBytes(32).toString('base64url')
  ctx.store.write({
    number, received: toMinute(ctx.now()), ...body,
    keyHash: sha256(key), group: groupOf(body), state: 'sent', fixedIn: null,
  })
  sendJson(res, 201, { number, key })
}

async function postStatus(ctx, req, res) {
  if (!ctx.statusLimiter.take(clientAddress(ctx.cfg, req))) {
    return sendJson(res, 429, { error: 'too many questions from here; try again in an hour' }, { 'Retry-After': '3600' })
  }
  const body = await readJson(req, LIMITS.smallBytes)
  if (!isObject(body) || unknownKey(body, ['numbers']) !== undefined || !Array.isArray(body.numbers)) {
    return sendJson(res, 400, { error: 'send {"numbers":[…]}' })
  }
  if (body.numbers.length > LIMITS.statusNumbers) return sendJson(res, 400, { error: 'at most 50 numbers at a time' })
  if (!body.numbers.every(n => typeof n === 'string' && NUMBER_RE.test(n))) return sendJson(res, 400, { error: 'numbers look like R-7K3F2' })
  const statuses = {}
  for (const number of body.numbers) {
    const r = ctx.store.index.get(number)
    statuses[number] = r ? { state: r.state, fixedIn: r.fixedIn } : { state: 'gone' }
  }
  sendJson(res, 200, { statuses })
}

const NO_REPORT = sha256('no report') // compared against when the number is unknown, to take the same time

function deleteReport(ctx, req, res, number) {
  const given = /^Key ([A-Za-z0-9_-]{1,100})$/.exec(req.headers.authorization ?? '')?.[1] ?? ''
  const r = NUMBER_RE.test(number) ? ctx.store.index.get(number) : undefined
  const match = crypto.timingSafeEqual(Buffer.from(sha256(given), 'hex'), Buffer.from(r?.keyHash ?? NO_REPORT, 'hex'))
  if (!match || !r || !given) return sendJson(res, 404, { error: 'not found' }) // same answer for wrong key and unknown number
  ctx.store.remove(number)
  res.writeHead(204, SECURITY_HEADERS)
  res.end()
}

// ---------- HTML with escaping by default ----------

class Html { constructor(s) { this.s = s } toString() { return this.s } }
const raw = s => new Html(s)
const ESCAPES = { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }
const show = v => v instanceof Html ? v.s : Array.isArray(v) ? v.map(show).join('')
  : v == null || v === false ? '' : String(v).replace(/[&<>"']/g, c => ESCAPES[c])
// Every value put into a template is escaped, unless it is itself an html`` piece.
const html = (strings, ...values) => raw(strings.reduce((out, s, i) => out + show(values[i - 1]) + s))

const CSS = `
:root{--ink:#1d2733;--soft:#5d6c7c;--line:#dde3ea;--steel:#36597d;--bg:#f3f5f8}
*{box-sizing:border-box}
body{margin:0;font:15px/1.5 system-ui,-apple-system,"Segoe UI",sans-serif;color:var(--ink);background:var(--bg)}
header{display:flex;justify-content:space-between;align-items:center;padding:10px 24px;background:#fff;border-bottom:1px solid var(--line)}
header a{font-weight:650;color:var(--ink);text-decoration:none}
header form{margin:0}
main{max-width:1100px;margin:24px auto;padding:0 24px}
h1{font-size:22px;margin:0 0 6px}
a{color:var(--steel)}
.card{background:#fff;border:1px solid var(--line);border-radius:10px;padding:16px 20px;margin:0 0 16px}
table{width:100%;border-collapse:collapse;background:#fff;border:1px solid var(--line);border-radius:10px;overflow:hidden;margin-bottom:16px}
th,td{padding:8px 12px;text-align:left;border-bottom:1px solid var(--line);vertical-align:top}
th{font-size:13px;font-weight:600;color:var(--soft);background:#f8fafc}
.fields th{width:160px}
.fields ol{margin:0;padding-left:22px}
pre{white-space:pre-wrap;overflow-wrap:anywhere;background:#141c26;color:#e7edf3;padding:16px;border-radius:10px;font:13px/1.5 ui-monospace,Menlo,Consolas,monospace}
code{font:13px ui-monospace,Menlo,Consolas,monospace}
.muted{color:var(--soft);font-size:13px}
.error{color:#a3352f;font-weight:600}
.badge{display:inline-block;margin:0 4px 2px 0;padding:0 8px;border-radius:999px;font-size:12px;font-weight:600;white-space:nowrap}
.sent{background:#fbe8c4;color:#77480a}.read{background:#dce6f2;color:#24466a}.fixed{background:#d5efdb;color:#1c5c2b}
.actions{display:flex;flex-wrap:wrap;gap:8px 20px;align-items:center}
.actions form,.filters{display:flex;gap:6px;align-items:center;margin:0}
.filters{margin-bottom:16px}
input,select,button{font:inherit;padding:6px 10px;border:1px solid var(--line);border-radius:6px;background:#fff;color:var(--ink)}
button{background:var(--steel);border-color:var(--steel);color:#fff;cursor:pointer}
button.plain{background:#fff;color:var(--ink);border-color:var(--line)}
button.danger{background:#a3352f;border-color:#a3352f}
.signin{max-width:380px;margin:10vh auto}
.signin label{display:block;margin:12px 0}
.signin input{display:block;width:100%;margin-top:4px}
`

function layout(title, body, csrf) {
  return html`<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="robots" content="noindex, nofollow"><title>${title} · Zirah reports</title><style>${raw(CSS)}</style></head>
<body><header><a href="/">Zirah reports</a>${csrf ? html`<form method="post" action="/sign-out">${csrfField(csrf)}<button class="plain">Sign out</button></form>` : ''}</header>
<main>${body}</main></body></html>`
}

const csrfField = csrf => html`<input type="hidden" name="csrf" value="${csrf}">`
const STATES = ['sent', 'read', 'fixed']
const PROBLEM_LABELS = { 'doesnt-work': 'Doesn’t work', 'looks-wrong': 'Looks wrong', 'too-slow': 'Too slow', 'closed-or-froze': 'Closed or froze', idea: 'Idea' }
const whatOf = r => r.kind === 'crash' ? (r.signal ?? 'Crash') : PROBLEM_LABELS[r.problemKind]
const when = iso => String(iso).replace('T', ' ').replace('Z', ' UTC')
const badge = (state, fixedIn) => html`<span class="badge ${state}">${state === 'fixed' && fixedIn ? `fixed in ${fixedIn}` : state}</span>`
const newestFirst = (a, b) => b.received.localeCompare(a.received) || a.number.localeCompare(b.number)

function signInPage(csrf, step, message = '') {
  const code = step === 'code'
  return layout('Sign in', html`<div class="card signin"><h1>Zirah reports</h1>
<p class="muted">Step ${code ? 2 : 1} of 2</p>${message ? html`<p class="error">${message}</p>` : ''}
<form method="post" action="${code ? '/sign-in/code' : '/sign-in'}">${csrfField(csrf)}
${code
    ? html`<label>6-digit code from your authenticator app<input name="code" inputmode="numeric" autocomplete="one-time-code" maxlength="6" required autofocus></label>`
    : html`<label>Password<input type="password" name="password" autocomplete="current-password" required autofocus></label>`}
<button>${code ? 'Sign in' : 'Next'}</button></form></div>`)
}
const tooManyTries = minutes => `Too many wrong tries. Wait ${minutes} minute${minutes === 1 ? '' : 's'}, then try again.`

// All reports in groups, newest group first. A group shows its newest report's app.
function buildGroups(reports) {
  const groups = new Map()
  for (const r of reports) {
    let g = groups.get(r.group)
    if (!g) groups.set(r.group, g = { id: r.group, reports: [], counts: { sent: 0, read: 0, fixed: 0 }, newest: '', sample: r })
    g.reports.push(r)
    g.counts[r.state]++
    if (r.received > g.newest) { g.newest = r.received; g.sample = r }
  }
  return [...groups.values()].sort((a, b) => b.newest.localeCompare(a.newest))
}

const stateCounts = counts => STATES.filter(s => counts[s]).map(s => html`<span class="badge ${s}">${counts[s]} ${s}</span>`)

function groupsPage(ctx, url, csrf) {
  const app = url.searchParams.get('app') ?? ''
  const state = url.searchParams.get('state') ?? ''
  const groups = buildGroups(ctx.store.index.values())
  const apps = new Map()
  for (const g of groups) if (!apps.has(g.sample.app.id)) apps.set(g.sample.app.id, g.sample.app.name)
  const shown = groups.filter(g => (!app || g.sample.app.id === app) && (!STATES.includes(state) || g.counts[state] > 0))
  const option = (value, label, current) => html`<option value="${value}"${value === current ? raw(' selected') : ''}>${label}</option>`
  const rows = shown.map(g => html`<tr>
<td><a href="/group/${g.id}">${g.sample.app.name}</a><div class="muted">${g.sample.app.id}</div></td>
<td>${whatOf(g.sample)}</td><td>${g.reports.length}</td><td>${when(g.newest)}</td><td>${stateCounts(g.counts)}</td></tr>`)
  return layout('Reports', html`<h1>Reports</h1>
<p class="muted">${ctx.store.index.size} reports in ${groups.length} groups. Each report is deleted ${LIMITS.keepDays} days after it arrived.</p>
<form class="filters" method="get" action="/">
<select name="app" aria-label="App">${option('', 'All apps', app)}${[...apps].map(([id, name]) => option(id, `${name} (${id})`, app))}</select>
<select name="state" aria-label="State">${option('', 'Any state', state)}${STATES.map(s => option(s, s, state))}</select>
<button class="plain">Show</button></form>
${shown.length
    ? html`<table><tr><th>App</th><th>Signal or problem</th><th>Reports</th><th>Newest</th><th>States</th></tr>${rows}</table>`
    : html`<p class="card">${app || state ? 'No groups match.' : 'No reports yet.'}</p>`}`, csrf)
}

// The three actions, for one report or a whole group.
function actionForms(target, csrf, what) {
  return html`<div class="card actions">
<form method="post" action="${target}">${csrfField(csrf)}<input type="hidden" name="do" value="read"><button class="plain">Mark read</button></form>
<form method="post" action="${target}">${csrfField(csrf)}<input type="hidden" name="do" value="fixed">
<label for="version">Fixed in</label><input id="version" name="version" placeholder="0.9.7" size="8" required><button>Mark fixed</button></form>
<form method="post" action="${target}">${csrfField(csrf)}<input type="hidden" name="do" value="delete">
<label><input type="checkbox" name="sure" value="yes" required> Yes, delete ${what}</label><button class="danger">Delete</button></form></div>`
}

function groupPage(ctx, groupId, csrf) {
  const reports = [...ctx.store.index.values()].filter(r => r.group === groupId).sort(newestFirst)
  if (!reports.length) return null
  const g = buildGroups(reports)[0]
  const frames = (g.sample.frames ?? []).slice(0, 3)
  return layout(g.sample.app.name, html`<p><a href="/">← All groups</a></p>
<h1>${g.sample.app.name} · ${whatOf(g.sample)}</h1>
<p class="muted">${g.sample.app.id} · ${g.sample.kind} · ${reports.length} report${reports.length === 1 ? '' : 's'} ${stateCounts(g.counts)}</p>
${frames.length ? html`<div class="card"><div class="muted">First frames</div>${frames.map(f => html`<div><code>${f}</code></div>`)}</div>` : ''}
${actionForms(`/group/${groupId}`, csrf, 'all of them')}
<table><tr><th>Number</th><th>Received</th><th>App version</th><th>Zirah</th><th>Arch</th><th>Sent by</th><th>State</th></tr>
${reports.map(r => html`<tr><td><a href="/report/${r.number}">${r.number}</a></td><td>${when(r.received)}</td><td>${r.app.version}</td>
<td>${r.zirah}</td><td>${r.arch}</td><td>${r.sentBy}</td><td>${badge(r.state, r.fixedIn)}</td></tr>`)}</table>`, csrf)
}

function reportPage(ctx, number, csrf) {
  const r = ctx.store.read(number)
  const row = (label, value) => html`<tr><th>${label}</th><td>${value}</td></tr>`
  return layout(r.number, html`<p><a href="/group/${r.group}">← This report’s group</a></p>
<h1>${r.number} ${badge(r.state, r.fixedIn)}</h1>
${actionForms(`/report/${r.number}`, csrf, 'this report')}
<table class="fields">
${row('Received', when(r.received))}${row('Kind', r.kind)}
${row('App', html`${r.app.name} <span class="muted">${r.app.id}</span>`)}${row('App version', r.app.version)}
${r.kind === 'crash' ? row('Signal', r.signal ?? '—') : row('Problem', PROBLEM_LABELS[r.problemKind])}
${row('Sent by', r.sentBy)}
${r.consent ? row('Consent', html`since ${r.consent.since} · words: ${r.consent.words}`) : ''}
${row('Zirah', r.zirah)}${row('Arch', r.arch)}${row('Format', r.format)}
${row('State', r.state === 'fixed' ? `fixed in ${r.fixedIn}` : r.state)}
${r.frames?.length ? row('Frames', html`<ol>${r.frames.map(f => html`<li><code>${f}</code></li>`)}</ol>`) : ''}
</table>
<h2>Report text</h2><pre>${r.text}</pre>`, csrf)
}

// ---------- The reading page: sign-in, pages, actions ----------

function cookieId(ctx, req) {
  for (const part of String(req.headers.cookie ?? '').split(';')) {
    const [name, value] = part.trim().split('=')
    if (name === ctx.cookieName && /^[A-Za-z0-9_-]{43}$/.test(value ?? '')) return value
  }
  return null
}
const cookie = (ctx, id, maxAgeSeconds) => `${ctx.cookieName}=${id}; HttpOnly;${ctx.secure ? ' Secure;' : ''} SameSite=Strict; Path=/` +
  (maxAgeSeconds === undefined ? '' : `; Max-Age=${maxAgeSeconds}`)

// A session's form token, or for someone not signed in, one derived from their cookie.
const csrfFor = (ctx, id) => ctx.sessions.csrf(id) ?? hmac(ctx.formSecret, id)

// Reads a posted form and checks its CSRF token against the visitor's cookie.
async function readForm(ctx, req) {
  if (!/^application\/x-www-form-urlencoded\s*(;|$)/i.test(req.headers['content-type'] ?? '')) throw new HttpError(400, 'Send the form from the page.')
  const form = new URLSearchParams((await readBody(req, LIMITS.smallBytes)).toString('utf8'))
  const id = cookieId(ctx, req)
  if (!id || !safeEqual(form.get('csrf') ?? '', csrfFor(ctx, id))) throw new HttpError(403, 'This form has expired. Open the page again and retry.')
  return { id, form }
}

function home(ctx, req, res, url) {
  const id = cookieId(ctx, req)
  if (ctx.sessions.get(id, 'in')) return sendHtml(res, 200, groupsPage(ctx, url, csrfFor(ctx, id)))
  if (ctx.sessions.get(id, 'code')) return sendHtml(res, 200, signInPage(csrfFor(ctx, id), 'code'))
  const visitor = id ?? randomId()
  sendHtml(res, 200, signInPage(csrfFor(ctx, visitor), 'password'), id ? {} : { 'Set-Cookie': cookie(ctx, visitor) })
}

async function signIn(ctx, req, res) {
  const { id, form } = await readForm(ctx, req)
  const address = clientAddress(ctx.cfg, req)
  const result = await ctx.guard.serial(async () => {
    const wait = ctx.guard.waitMinutes(address)
    if (wait) return wait
    const right = await verifyPassword((form.get('password') ?? '').slice(0, 1024), ctx.cfg.readerPasswordHash)
    if (!right) ctx.guard.fail(address)
    return right
  })
  if (typeof result === 'number') return sendHtml(res, 429, signInPage(csrfFor(ctx, id), 'password', tooManyTries(result)))
  if (!result) return sendHtml(res, 401, signInPage(csrfFor(ctx, id), 'password', 'That password is not right.'))
  ctx.sessions.end(id)
  const pending = ctx.sessions.start('code', LIMITS.codeStep)
  redirect(res, '/', { 'Set-Cookie': cookie(ctx, pending, LIMITS.codeStep / 1000) })
}

async function signInCode(ctx, req, res) {
  const { id, form } = await readForm(ctx, req)
  if (!ctx.sessions.get(id, 'code')) return redirect(res, '/')
  const address = clientAddress(ctx.cfg, req)
  const wait = ctx.guard.waitMinutes(address)
  if (wait) return sendHtml(res, 429, signInPage(csrfFor(ctx, id), 'code', tooManyTries(wait)))
  const code = (form.get('code') ?? '').trim()
  const step = /^\d{6}$/.test(code) ? matchTotp(ctx.cfg.totpSecret, code, ctx.now()) : null
  if (step === null || step <= ctx.lastCodeStep) { // a code works only once
    ctx.guard.fail(address)
    return sendHtml(res, 401, signInPage(csrfFor(ctx, id), 'code', 'That code is not right. Codes change every 30 seconds.'))
  }
  ctx.lastCodeStep = step
  ctx.sessions.end(id)
  const session = ctx.sessions.start('in', LIMITS.session) // a new id, so a cookie seen before sign-in is useless
  redirect(res, '/', { 'Set-Cookie': cookie(ctx, session, LIMITS.session / 1000) })
}

async function signOut(ctx, req, res) {
  const { id } = await readForm(ctx, req)
  ctx.sessions.end(id)
  redirect(res, '/', { 'Set-Cookie': cookie(ctx, '', 0) })
}

// Mark read / Mark fixed in <version> / Delete, for the given report numbers.
// "Mark read" on a whole group leaves fixed reports alone; on one report it also undoes "fixed".
function applyAction(ctx, numbers, form, single) {
  const what = form.get('do')
  const change = fn => { for (const n of numbers) { const r = ctx.store.read(n); fn(r); ctx.store.write(r) } }
  if (what === 'delete') {
    if (form.get('sure') !== 'yes') throw new HttpError(400, 'Tick “Yes, delete” first.')
    for (const n of numbers) ctx.store.remove(n)
  } else if (what === 'fixed') {
    const version = (form.get('version') ?? '').trim()
    if (!VERSION_RE.test(version)) throw new HttpError(400, 'Write the version it is fixed in, like 0.9.7.')
    change(r => { r.state = 'fixed'; r.fixedIn = version })
  } else if (what === 'read') {
    change(r => { if (single || r.state === 'sent') { r.state = 'read'; r.fixedIn = null } })
  } else throw new HttpError(400, 'Unknown action.')
  return what
}

async function reportAction(ctx, req, res, number) {
  const { id, form } = await readForm(ctx, req)
  if (!ctx.sessions.get(id, 'in')) return redirect(res, '/')
  const r = ctx.store.index.get(number)
  if (!r) throw new HttpError(404, 'That report is gone.')
  const done = applyAction(ctx, [number], form, true)
  const groupLeft = [...ctx.store.index.values()].some(o => o.group === r.group)
  redirect(res, done !== 'delete' ? `/report/${number}` : groupLeft ? `/group/${r.group}` : '/')
}

async function groupAction(ctx, req, res, groupId) {
  const { id, form } = await readForm(ctx, req)
  if (!ctx.sessions.get(id, 'in')) return redirect(res, '/')
  const numbers = [...ctx.store.index.values()].filter(r => r.group === groupId).map(r => r.number)
  if (!numbers.length) throw new HttpError(404, 'That group is gone.')
  redirect(res, applyAction(ctx, numbers, form, false) === 'delete' ? '/' : `/group/${groupId}`)
}

// A signed-in page, or the way back to sign-in.
function readerPage(ctx, req, res, render) {
  const id = cookieId(ctx, req)
  if (!ctx.sessions.get(id, 'in')) return redirect(res, '/')
  const page = render(csrfFor(ctx, id))
  if (!page) throw new HttpError(404, 'Nothing here; it may have been deleted.')
  sendHtml(res, 200, page)
}

// ---------- Routes ----------

async function route(ctx, req, res) {
  const url = new URL(req.url, 'http://receiver')
  const p = url.pathname, m = req.method
  let hit
  if (p === '/v1/reports' && m === 'POST') return postReport(ctx, req, res)
  if (p === '/v1/status' && m === 'POST') return postStatus(ctx, req, res)
  if ((hit = /^\/v1\/reports\/([^/]+)$/.exec(p)) && m === 'DELETE') return deleteReport(ctx, req, res, hit[1])
  if (p.startsWith('/v1/')) return sendJson(res, 404, { error: 'not found' })

  if (p === '/' && m === 'GET') return home(ctx, req, res, url)
  if (p === '/sign-in' && m === 'POST') return signIn(ctx, req, res)
  if (p === '/sign-in/code' && m === 'POST') return signInCode(ctx, req, res)
  if (p === '/sign-out' && m === 'POST') return signOut(ctx, req, res)
  if ((hit = /^\/group\/([0-9a-f]{16})$/.exec(p))) {
    if (m === 'GET') return readerPage(ctx, req, res, csrf => groupPage(ctx, hit[1], csrf))
    if (m === 'POST') return groupAction(ctx, req, res, hit[1])
  }
  if ((hit = /^\/report\/(R-[0-9A-Z]{5})$/.exec(p)) && NUMBER_RE.test(hit[1])) {
    if (m === 'GET') return readerPage(ctx, req, res, csrf => ctx.store.index.has(hit[1]) && reportPage(ctx, hit[1], csrf))
    if (m === 'POST') return reportAction(ctx, req, res, hit[1])
  }
  throw new HttpError(404, 'Nothing here.')
}

// ---------- Starting ----------

// Starts the receiver. Options are the config fields, plus `host` (where to listen)
// and `now` (a clock, for tests). Resolves to { port, purge, close }.
export async function startReceiver(options = {}) {
  const cfg = { ...DEFAULTS, ...options }
  if (!cfg.readerPasswordHash || !cfg.totpSecret) {
    throw new Error('no reader password or code secret: run "node receiver.mjs setup" (or set REPORTS_PASSWORD_HASH and REPORTS_TOTP_SECRET)')
  }
  base32Decode(cfg.totpSecret) // fails early on a mistyped secret
  const now = options.now ?? Date.now
  const secure = !String(cfg.publicUrl).startsWith('http://')
  const ctx = {
    cfg, now, secure,
    cookieName: secure ? '__Host-session' : 'session',
    store: openStore(path.resolve(HERE, cfg.dataDir)),
    limiter: makeRateLimiter(now, LIMITS.reportsPerHour),
    statusLimiter: makeRateLimiter(now, LIMITS.statusPerHour),
    guard: makeSignInGuard(now),
    sessions: makeSessions(now),
    formSecret: crypto.randomBytes(32), // signs the sign-in form's token; memory only
    lastCodeStep: -Infinity,
  }
  const purge = () => purgeOld(ctx.store, now)
  purge()
  const hourly = setInterval(() => { purge(); ctx.limiter.rotate(); ctx.statusLimiter.rotate(); ctx.guard.sweep(); ctx.sessions.sweep() }, HOUR)
  hourly.unref()

  const server = http.createServer((req, res) => { route(ctx, req, res).catch(err => fail(req, res, err)) })
  server.headersTimeout = 10_000
  server.requestTimeout = 30_000
  await new Promise((resolve, reject) => {
    server.once('error', reject)
    server.listen({ port: Number(cfg.port), host: cfg.host }, resolve)
  })
  return {
    port: server.address().port,
    purge,
    close() {
      clearInterval(hourly)
      return new Promise(resolve => { server.close(resolve); server.closeAllConnections() })
    },
  }
}

// ---------- setup: making config.json ----------

// Asks questions on the terminal; `hidden` answers are not shown while typed.
function makeAsker() {
  const input = process.stdin
  const lines = []
  let partial = '', ended = false, wake = null, afterCR = false
  input.setEncoding('utf8')
  input.on('data', chunk => {
    for (const ch of chunk) {
      if (ch === '\u0003') { process.stdout.write('\n'); process.exit(130) } // Ctrl-C while typing a hidden answer
      if (ch === '\n' && afterCR) { afterCR = false; continue }
      afterCR = ch === '\r'
      if (ch === '\r' || ch === '\n') { lines.push(partial); partial = '' }
      else if (ch === '\u007f' || ch === '\b') partial = partial.slice(0, -1)
      else partial += ch
    }
    wake?.()
  })
  input.on('end', () => { ended = true; if (partial) lines.push(partial); wake?.() })
  return async (question, hidden = false) => {
    process.stdout.write(question)
    const rawMode = hidden && input.isTTY
    if (rawMode) input.setRawMode(true)
    input.resume()
    while (!lines.length && !ended) await new Promise(resolve => { wake = resolve })
    if (rawMode) { input.setRawMode(false); process.stdout.write('\n') }
    input.pause()
    return lines.shift() ?? ''
  }
}

async function setup() {
  const file = path.join(HERE, 'config.json')
  const ask = makeAsker()
  const old = fs.existsSync(file) ? JSON.parse(fs.readFileSync(file, 'utf8')) : {}
  if (old.readerPasswordHash && !/^y/i.test(await ask('config.json already has a password. Make a new password and a new code secret? [y/N] '))) {
    console.log('Nothing changed.')
    return
  }
  let password = await ask('Reader password (at least 12 characters; leave empty to have one made): ', true)
  if (!password) {
    password = crypto.randomBytes(18).toString('base64url')
    console.log(`\nYour reader password, shown only this once:\n\n    ${password}\n`)
  } else if (password.length < 12) {
    throw new Error('the password needs at least 12 characters')
  } else if (await ask('The same password again: ', true) !== password) {
    throw new Error('the two passwords are not the same')
  }
  const publicUrl = (await ask(`Public address [${old.publicUrl ?? DEFAULTS.publicUrl}]: `)).trim() || old.publicUrl || DEFAULTS.publicUrl
  const trustProxy = /^y/i.test(await ask('Does a proxy in front put the visitor’s address first in X-Forwarded-For? [y/N] '))
  const totpSecret = base32Encode(crypto.randomBytes(20))
  const config = {
    port: old.port ?? DEFAULTS.port, dataDir: old.dataDir ?? DEFAULTS.dataDir, publicUrl, trustProxy,
    readerPasswordHash: hashPassword(password), totpSecret,
  }
  writeAtomic(file, JSON.stringify(config, null, 2) + '\n')
  console.log(`\nSaved ${file} (readable only by you).`)
  console.log('\nAdd this to your authenticator app (scan it as a QR code, or paste it):\n')
  console.log(`    ${otpauthUri(totpSecret, publicUrl)}\n`)
  console.log(`Or type the secret by hand: ${totpSecret}\n`)
}

async function main(command) {
  if (command === 'setup') return setup()
  if (command) { console.error('Usage: node receiver.mjs [setup]'); process.exitCode = 2; return }
  const cfg = loadConfig()
  const receiver = await startReceiver(cfg)
  console.log(`receiver: listening on port ${receiver.port}, keeping reports in ${cfg.dataDir}`)
  for (const signal of ['SIGTERM', 'SIGINT']) process.once(signal, () => receiver.close().then(() => process.exit(0)))
}

const runDirectly = (() => {
  try { return fs.realpathSync(process.argv[1]) === fs.realpathSync(fileURLToPath(import.meta.url)) } catch { return false }
})()
if (runDirectly) {
  main(process.argv[2]).then(() => { if (process.argv[2] === 'setup') process.exit(0) }, err => {
    console.error(`receiver: ${err.message}`)
    process.exit(1)
  })
}
