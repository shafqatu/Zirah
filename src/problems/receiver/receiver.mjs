#!/usr/bin/env node
// Zirah problem-report receiver (https://reports.zirah.org), the coat for any computer with Node.
//
// Zirah computers send cleaned bug and crash reports here, only after the person
// said yes. Each report is kept as one JSON file for 90 days. The sender can ask
// for a report's state and delete it with its key. The project owner reads the
// reports on a private page behind a password and a 6-digit code.
// A check of a computer may also ask for a row on the public list of computers
// (GET /v1/computers, read by zirah.org): kept apart, one small file per row.
// No IP addresses are kept, nothing is logged per request. Built-in modules only.
// The rules are in rules.mjs and the pages in pages.mjs, which worker.js (the coat for
// Cloudflare's Workers) uses too.
//
//   node receiver.mjs          run the server
//   node receiver.mjs setup    make config.json (password + sign-in code secret)

import http from 'node:http'
import crypto from 'node:crypto'
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import {
  LIMITS, MINUTE, HOUR, HttpError, NUMBER_RE, checkReport, groupOf, newNumber, newKey, hashKey,
  keyFromHeader, keyMatches, makeRecord, checkStatusAsk, statusOf, isExpired, planAction, changeFor, applyChange,
  newestFirst, buildGroups, groupsView, makeFloodCounter, isJsonType, isFormType, wrongType, tooLarge, utf8, parseJson,
  pickedFrom, downloadFile, forReader, wantsRow, listRow, computersFile, planRowAction, rowStays, rowsNewestFirst,
  ROW_STATES, LIST_HEADERS,
} from './rules.mjs'
import {
  SECURITY_HEADERS, problemPage, signInPage, tooManyTries, groupsPage, groupPage, reportPage, computersPage,
} from './pages.mjs'

export { checkReport }

const HERE = path.dirname(fileURLToPath(import.meta.url))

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

const randomId = () => crypto.randomBytes(32).toString('base64url') // 43 characters
const hmac = (key, text) => crypto.createHmac('sha256', key).update(text).digest('base64url')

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

// The rows for the public list of computers: one small JSON file each in dataDir/computers,
// all of them in memory (a row is a few hundred bytes). The list itself is made again only
// when a row changes.
function openRows(dataDir) {
  const dir = path.join(dataDir, 'computers')
  fs.mkdirSync(dir, { recursive: true, mode: 0o700 })
  const fileOf = number => path.join(dir, `${number}.json`)
  const rows = new Map()
  let list = null
  for (const name of fs.readdirSync(dir)) {
    if (name.endsWith('.tmp')) { fs.rmSync(path.join(dir, name), { force: true }); continue }
    const number = name.replace(/\.json$/, '')
    if (!NUMBER_RE.test(number) || name !== `${number}.json`) continue
    try {
      const w = JSON.parse(fs.readFileSync(fileOf(number), 'utf8'))
      if (w.number === number && ROW_STATES.includes(w.state)) rows.set(number, w)
    } catch { console.error(`receiver: skipped an unreadable file, computers/${name}`) }
  }
  return {
    rows,
    write(w) { writeAtomic(fileOf(w.number), JSON.stringify(w, null, 1) + '\n'); rows.set(w.number, w); list = null },
    remove(number) { if (!rows.has(number)) return; fs.rmSync(fileOf(number), { force: true }); rows.delete(number); list = null },
    // When a report goes: its row too, unless it is on the list (and the key didn't remove it)
    reportGone(number, byKey) { if (rows.has(number) && !rowStays(rows.get(number), byKey)) this.remove(number) },
    list() { return (list ??= JSON.stringify(computersFile(rows.values()))) },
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

// Deletes reports received more than 90 days ago (or with an unreadable date), and their
// rows for the list unless they are on it.
function purgeOld(store, rows, now) {
  let removed = 0
  for (const [number, r] of store.index) {
    if (isExpired(r.received, now())) { rows.reportGone(number, false); store.remove(number); removed++ }
  }
  if (removed) console.log(`receiver: removed ${removed} report(s) older than ${LIMITS.keepDays} days`)
  return removed
}

// ---------- Flood limit without keeping addresses ----------
// rules.mjs's flood counter: an address becomes HMAC(salt, address). The salt lives only
// in memory and is replaced every hour, which also drops every count.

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
    if (Number(req.headers['content-length']) > limit) return reject(tooLarge())
    const chunks = []
    let size = 0
    const onData = chunk => {
      size += chunk.length
      if (size <= limit) return chunks.push(chunk)
      req.off('data', onData)
      reject(tooLarge())
    }
    req.on('data', onData)
    req.on('end', () => resolve(Buffer.concat(chunks)))
    req.on('error', reject)
  })
}

async function readJson(req, limit) {
  if (!isJsonType(req.headers['content-type'])) throw wrongType()
  return parseJson(utf8(await readBody(req, limit)))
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
  sendHtml(res, status, problemPage(message), headers)
}

// ---------- The API Zirah computers use ----------

async function postReport(ctx, req, res) {
  if (!await ctx.limiter.take(clientAddress(ctx.cfg, req))) {
    return sendJson(res, 429, { error: 'too many reports from here; try again in an hour' }, { 'Retry-After': '3600' })
  }
  const body = await readJson(req, LIMITS.reportBytes)
  const problem = checkReport(body)
  if (problem) return sendJson(res, 400, { error: problem })
  const key = newKey()
  const [keyHash, group] = await Promise.all([hashKey(key), groupOf(body)])
  if (ctx.store.index.size >= LIMITS.maxReports) return sendJson(res, 503, { error: 'the receiver is full; try again later' })
  // (never a number a shown row still has, whose report is gone)
  const number = newNumber(n => ctx.store.index.has(n) || ctx.rows.rows.has(n))
  const now = ctx.now()
  // The row first: a report is never kept without the row it asked for
  if (wantsRow(body)) ctx.rows.write(listRow(number, now, body, keyHash))
  ctx.store.write(makeRecord(number, now, body, keyHash, group))
  sendJson(res, 201, { number, key })
}

async function postStatus(ctx, req, res) {
  if (!await ctx.statusLimiter.take(clientAddress(ctx.cfg, req))) {
    return sendJson(res, 429, { error: 'too many questions from here; try again in an hour' }, { 'Retry-After': '3600' })
  }
  const body = await readJson(req, LIMITS.smallBytes)
  const problem = checkStatusAsk(body)
  if (problem) return sendJson(res, 400, { error: problem })
  const statuses = {}
  for (const number of body.numbers) statuses[number] = statusOf(ctx.store.index.get(number))
  sendJson(res, 200, { statuses })
}

// The report and its row on the list; a shown row whose report is gone, by the row's own key.
async function deleteReport(ctx, req, res, number) {
  const given = keyFromHeader(req.headers.authorization)
  const r = NUMBER_RE.test(number) ? ctx.store.index.get(number) ?? ctx.rows.rows.get(number) : undefined
  // the same answer for a wrong key and an unknown number
  if (!await keyMatches(given, r?.keyHash) || !r) return sendJson(res, 404, { error: 'not found' })
  ctx.rows.reportGone(number, true)
  ctx.store.remove(number)
  res.writeHead(204, SECURITY_HEADERS)
  res.end()
}

// The public list of computers, for zirah.org's page: the one answer with CORS.
async function listComputers(ctx, req, res) {
  if (!await ctx.listLimiter.take(clientAddress(ctx.cfg, req))) {
    return sendJson(res, 429, { error: 'too many questions from here; try again in an hour' }, { 'Retry-After': '3600', ...LIST_HEADERS, 'Cache-Control': 'no-store' })
  }
  send(res, 200, 'application/json; charset=utf-8', ctx.rows.list(), LIST_HEADERS)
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
  if (!isFormType(req.headers['content-type'])) throw new HttpError(400, 'Send the form from the page.')
  const form = new URLSearchParams((await readBody(req, LIMITS.smallBytes)).toString('utf8'))
  const id = cookieId(ctx, req)
  if (!id || !safeEqual(form.get('csrf') ?? '', csrfFor(ctx, id))) throw new HttpError(403, 'This form has expired. Open the page again and retry.')
  return { id, form }
}

function home(ctx, req, res, url) {
  const id = cookieId(ctx, req)
  if (ctx.sessions.get(id, 'in')) {
    const groups = buildGroups(ctx.store.index.values())
    const app = url.searchParams.get('app') ?? '', state = url.searchParams.get('state') ?? ''
    const computers = Object.fromEntries(ROW_STATES.map(s => [s, 0]))
    for (const w of ctx.rows.rows.values()) computers[w.state]++
    const view = { ...groupsView(groups, { app, state }), totalReports: ctx.store.index.size, totalGroups: groups.length, app, state, computers }
    return sendHtml(res, 200, groupsPage(view, { csrf: csrfFor(ctx, id) }))
  }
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

// Mark read / Mark fixed in <version> / Delete, for the given report numbers (rules.mjs says
// what each one does).
function applyAction(ctx, numbers, form, single) {
  const plan = planAction(form)
  const change = changeFor(plan, single)
  for (const n of numbers) {
    if (change.remove) { ctx.rows.reportGone(n, false); ctx.store.remove(n); continue }
    const r = ctx.store.read(n)
    if (applyChange(r, change)) ctx.store.write(r)
  }
  return plan.what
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

// The rows for the list, by state, newest first; Show / Leave out.
function computersView(ctx, csrf) {
  const view = { counts: Object.fromEntries(ROW_STATES.map(s => [s, 0])) }
  for (const state of ROW_STATES) view[state] = []
  for (const w of [...ctx.rows.rows.values()].sort(rowsNewestFirst)) {
    view.counts[w.state]++
    const { keyHash, ...row } = w
    if (view[w.state].length < 500) view[w.state].push({ ...row, report: ctx.store.index.has(w.number) })
  }
  return computersPage(view, { csrf })
}

async function computerAction(ctx, req, res, number) {
  const { id, form } = await readForm(ctx, req)
  if (!ctx.sessions.get(id, 'in')) return redirect(res, '/')
  const w = ctx.rows.rows.get(number)
  if (!w) throw new HttpError(404, 'That computer is gone from the list.')
  const state = planRowAction(form)
  // Left out with its report gone: nothing keeps it any more
  if (state === 'left-out' && !ctx.store.index.has(number)) ctx.rows.remove(number)
  else ctx.rows.write({ ...w, state })
  redirect(res, '/computers')
}

function groupView(ctx, groupId, csrf) {
  const reports = [...ctx.store.index.values()].filter(r => r.group === groupId).sort(newestFirst)
  if (!reports.length) return null
  const g = buildGroups(reports)[0]
  return groupPage({ id: groupId, sample: g.sample, counts: g.counts, reports }, { csrf })
}

// Download all / selected / this group / this report: one JSON file, nothing changes.
function download(ctx, req, res, url) {
  if (!ctx.sessions.get(cookieId(ctx, req), 'in')) return redirect(res, '/')
  const picked = pickedFrom(url.searchParams)
  if (!picked) throw new HttpError(400, 'Tick the groups you want first, then press Download selected.')
  const groups = new Set(picked.groups), numbers = new Set(picked.reports)
  const chosen = [...ctx.store.index.values()].filter(r => picked.all || groups.has(r.group) || numbers.has(r.number)).sort(newestFirst)
  if (!chosen.length) throw new HttpError(404, 'Nothing here; it may have been deleted.')
  const file = downloadFile(chosen.map(r => forReader(ctx.store.read(r.number))), { now: new Date(ctx.now()).toISOString(), picked })
  send(res, 200, 'application/json; charset=utf-8', file.text, { 'Content-Disposition': `attachment; filename="${file.name}"` })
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
  if (p === '/v1/computers' && m === 'GET') return listComputers(ctx, req, res)
  if (p.startsWith('/v1/')) return sendJson(res, 404, { error: 'not found' })

  if (p === '/' && m === 'GET') return home(ctx, req, res, url)
  if (p === '/sign-in' && m === 'POST') return signIn(ctx, req, res)
  if (p === '/sign-in/code' && m === 'POST') return signInCode(ctx, req, res)
  if (p === '/sign-out' && m === 'POST') return signOut(ctx, req, res)
  if (p === '/download' && m === 'GET') return download(ctx, req, res, url)
  if (p === '/computers' && m === 'GET') return readerPage(ctx, req, res, csrf => computersView(ctx, csrf))
  if ((hit = /^\/computer\/(R-[0-9A-Z]{5})$/.exec(p)) && NUMBER_RE.test(hit[1]) && m === 'POST') return computerAction(ctx, req, res, hit[1])
  if ((hit = /^\/group\/([0-9a-f]{16})$/.exec(p))) {
    if (m === 'GET') return readerPage(ctx, req, res, csrf => groupView(ctx, hit[1], csrf))
    if (m === 'POST') return groupAction(ctx, req, res, hit[1])
  }
  if ((hit = /^\/report\/(R-[0-9A-Z]{5})$/.exec(p)) && NUMBER_RE.test(hit[1])) {
    if (m === 'GET') return readerPage(ctx, req, res, csrf => ctx.store.index.has(hit[1]) && reportPage(ctx.store.read(hit[1]), { csrf }))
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
    rows: openRows(path.resolve(HERE, cfg.dataDir)),
    limiter: makeFloodCounter(now, LIMITS.reportsPerHour),
    statusLimiter: makeFloodCounter(now, LIMITS.statusPerHour),
    listLimiter: makeFloodCounter(now, LIMITS.statusPerHour), // the public list: as many, counted apart
    guard: makeSignInGuard(now),
    sessions: makeSessions(now),
    formSecret: crypto.randomBytes(32), // signs the sign-in form's token; memory only
    lastCodeStep: -Infinity,
  }
  const purge = () => purgeOld(ctx.store, ctx.rows, now)
  purge()
  const hourly = setInterval(() => { purge(); ctx.limiter.rotate(); ctx.statusLimiter.rotate(); ctx.listLimiter.rotate(); ctx.guard.sweep(); ctx.sessions.sweep() }, HOUR)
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
