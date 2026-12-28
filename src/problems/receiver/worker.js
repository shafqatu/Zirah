// SPDX-License-Identifier: GPL-3.0-or-later
// The receiver (rules.mjs, pages.mjs) on Cloudflare's Workers, at https://reports.zirah.org:
// no machine to look after. Set up in wrangler.toml; how to put it up: README.md, "On Cloudflare".
//
//   /v1/…    for Zirah computers, exactly as receiver.mjs answers it. Not behind Access.
//            GET /v1/computers is the public list of computers (zirah.org/computers.html):
//            the one answer with CORS, for https://zirah.org only.
//   /read/…  the reading page, behind Cloudflare Access. Every request here must carry a
//            token from Access that this Worker checks itself (access.mjs); without one,
//            nothing is shown. There is no password and no code of its own.
//   /        sends the reader on to /read/.
//
// The reports live in one Durable Object with SQLite ("Reports"), which deletes them 90 days
// after they came with its alarm. Floods are counted twice, never by address: at the door
// with Cloudflare's rate limiter, keyed by HMAC(salt of this hour, address); and in the
// object's memory as receiver.mjs does (20 reports and 120 questions an hour).

import { DurableObject } from 'cloudflare:workers'
import {
  LIMITS, HttpError, NUMBER_RE, STATES, checkReport, groupOf, newNumber, newKey, hashKey, keyFromHeader, keyMatches,
  makeRecord, checkStatusAsk, statusOf, oldestKept, expiresAt, planAction, changeFor, jsonFrom, isJsonType, isFormType,
  tooLarge, utf8, oneHome, makeAddressCoder, makeFloodCounter, sameText, b64url, fromB64url, randomBytes,
  pickedFrom, downloadFile, wantsRow, listRow, publicRow, planRowAction, ROW_STATES, LIST, LIST_HEADERS,
} from './rules.mjs'
import { SECURITY_HEADERS, problemPage, groupsPage, groupPage, reportPage, computersPage } from './pages.mjs'
import { makeAccessCheck, isReader } from './access.mjs'

export const READ = '/read'                       // where the reading page is; Access covers it
const SIGN_OUT = '/cdn-cgi/access/logout'         // Access's own way out
const PAGE_ROWS = 500                             // the most groups, or reports of a group, on one page
const NOT_FOR_YOU = 'This page is only for the reader of the reports, signed in through Cloudflare Access.\n'
const FORM_EXPIRED = 'This form has expired. Open the page again and retry.'

// ---------- Answers ----------

const headers = (type, more = {}) => ({ ...SECURITY_HEADERS, ...(type && { 'Content-Type': type }), ...more })
const json = (status, obj, more) => new Response(JSON.stringify(obj), { status, headers: headers('application/json; charset=utf-8', more) })
const html = (status, page) => new Response(String(page), { status, headers: headers('text/html; charset=utf-8') })
const words = (status, text) => new Response(text, { status, headers: headers('text/plain; charset=utf-8') })
const seeOther = to => new Response(null, { status: 303, headers: headers(null, { Location: to }) })
const answer = a => a.status === 204 ? new Response(null, { status: 204, headers: headers(null) }) : json(a.status, a.json, a.headers)

// ---------- The front: every request comes here first ----------

// Kept while this copy of the Worker runs (Cloudflare may run several, and starts new ones
// often): the salt for door codes, and Access's keys.
let doorCoder = null
let access = { key: null, check: null }

export default {
  async fetch(request, env) {
    const url = new URL(request.url)
    const api = url.pathname.startsWith('/v1/')
    try {
      if (api) return await zirahApi(request, env, url)
      if (url.pathname === READ || url.pathname.startsWith(READ + '/')) return await readingPage(request, env, url)
      if (url.pathname === '/' && request.method === 'GET') return seeOther(READ + '/')
      return words(404, 'This is where Zirah computers send problem reports.\n')
    } catch (err) {
      // Only the error's kind: never an address, a header or anything from a report.
      console.error(`receiver: internal error (${err?.code ?? err?.name ?? 'unknown'})`)
      return api ? json(500, { error: 'something went wrong on the receiver' }) : html(500, problemPage('Something went wrong on the receiver.', { base: READ }))
    }
  },
}

// The one object that holds the reports. JURISDICTION ("eu") keeps it, and so the reports,
// in that part of the world; decided once, before the first report (README.md).
function reportsObject(env) {
  const space = env.JURISDICTION ? env.REPORTS.jurisdiction(env.JURISDICTION) : env.REPORTS
  return space.get(space.idFromName('reports'))
}

// Cloudflare's rate limiter (wrangler.toml), counted per minute and per place. It is told
// only HMAC(salt, home); the salt is this copy's own, in memory, new every hour.
async function door(limiter, home) {
  if (!limiter) return true
  doorCoder ??= makeAddressCoder(() => Date.now())
  return (await limiter.limit({ key: await doorCoder.code(home) })).success
}

// Reads at most `limit` bytes: { tooLarge } or { bytes }. Says too large from the
// Content-Length alone when it can, and stops as soon as a streamed body goes over.
async function readUpTo(request, limit) {
  if (Number(request.headers.get('content-length')) > limit) return { tooLarge: true }
  if (!request.body) return { bytes: new Uint8Array(0) }
  const reader = request.body.getReader(), chunks = []
  let size = 0
  for (;;) {
    const { done, value } = await reader.read()
    if (done) break
    size += value.byteLength
    if (size > limit) { await reader.cancel().catch(() => {}); return { tooLarge: true } }
    chunks.push(value)
  }
  const bytes = new Uint8Array(size)
  let at = 0
  for (const c of chunks) { bytes.set(c, at); at += c.byteLength }
  return { bytes }
}

// A JSON body as the object wants it: { type, tooLarge, text }. The object checks it in
// receiver.mjs's order (after counting the request): type, size, then JSON.
async function jsonBody(request, limit) {
  const type = request.headers.get('content-type') ?? ''
  if (!isJsonType(type)) return { type, tooLarge: false, text: null }
  const got = await readUpTo(request, limit)
  return { type, tooLarge: Boolean(got.tooLarge), text: got.bytes ? utf8(got.bytes) : null }
}

// ---------- The API Zirah computers use (README.md, "For Zirah computers") ----------

async function zirahApi(request, env, url) {
  const p = url.pathname, m = request.method
  // The address goes no further than the object's memory, as in receiver.mjs; it is never written.
  const home = oneHome(request.headers.get('cf-connecting-ip') ?? '')
  const busy = what => json(429, { error: `too many ${what} from here; try again later` }, { 'Retry-After': '60' })
  let hit
  if (p === '/v1/reports' && m === 'POST') {
    if (!await door(env.REPORT_DOOR, home)) return busy('reports')
    return answer(await reportsObject(env).report(home, await jsonBody(request, LIMITS.reportBytes)))
  }
  if (p === '/v1/status' && m === 'POST') {
    if (!await door(env.ASK_DOOR, home)) return busy('questions')
    return answer(await reportsObject(env).status(home, await jsonBody(request, LIMITS.smallBytes)))
  }
  if ((hit = /^\/v1\/reports\/([^/]+)$/.exec(p)) && m === 'DELETE') {
    if (!await door(env.ASK_DOOR, home)) return busy('questions')
    return answer(await reportsObject(env).remove(hit[1], request.headers.get('authorization') ?? ''))
  }
  if (p === '/v1/computers' && m === 'GET') {
    // The public list, for the website: the same door as questions, and its own headers
    if (!await door(env.ASK_DOOR, home)) return json(429, { error: 'too many questions from here; try again later' }, { 'Retry-After': '60', ...LIST_HEADERS, 'Cache-Control': 'no-store' })
    const got = await reportsObject(env).listed()
    return new Response(got.text, { status: 200, headers: headers('application/json; charset=utf-8', LIST_HEADERS) })
  }
  return json(404, { error: 'not found' })
}

// ---------- The reading page ----------

function accessCheck(env) {
  const key = `${env.ACCESS_TEAM ?? ''} ${env.ACCESS_AUD ?? ''}`
  if (access.key !== key) access = { key, check: makeAccessCheck({ team: env.ACCESS_TEAM, aud: env.ACCESS_AUD }) }
  return access.check
}

async function readingPage(request, env, url) {
  // Only at its own address and over HTTPS: Access stands in front of nothing else.
  if (url.protocol !== 'https:' || url.hostname !== (env.HOST || 'reports.zirah.org')) return words(403, NOT_FOR_YOU)
  // Access let this person in, its token says so, and they are one of the readers.
  const claims = await accessCheck(env)(request.headers.get('cf-access-jwt-assertion'))
  if (!claims || !isReader(env.READERS, claims.email)) return words(403, NOT_FOR_YOU)
  // Forms are signed for this reader and this Access sign-in.
  const reader = `${claims.sub ?? ''}|${claims.iat ?? ''}|${claims.email}`
  const opts = { base: READ, signOutUrl: SIGN_OUT }
  const there = reportsObject(env)
  const p = url.pathname.slice(READ.length) || '/', m = request.method
  const missing = 'Nothing here; it may have been deleted.'
  let hit
  try {
    if (p === '/' && m === 'GET') {
      const filters = { app: url.searchParams.get('app') ?? '', state: url.searchParams.get('state') ?? '' }
      const got = await there.page(reader, { kind: 'groups', ...filters })
      return html(200, groupsPage(got.view, { ...opts, csrf: got.csrf }))
    }
    if (p === '/computers' && m === 'GET') {
      // The rows for the public list: Show / Leave out
      const got = await there.page(reader, { kind: 'computers' })
      return html(200, computersPage(got.view, { ...opts, csrf: got.csrf }))
    }
    if ((hit = /^\/computer\/(R-[0-9A-Z]{5})$/.exec(p)) && NUMBER_RE.test(hit[1]) && m === 'POST') {
      return await act(request, url, there, reader, { kind: 'computer', number: hit[1] })
    }
    if (p === '/download' && m === 'GET') {
      // Download all / selected / this group / this report: one JSON file, nothing changes
      const picked = pickedFrom(url.searchParams)
      if (!picked) throw new HttpError(400, 'Tick the groups you want first, then press Download selected.')
      const file = await there.download(picked, new Date().toISOString())
      if (!file.count && !file.leftOut) throw new HttpError(404, missing)
      return new Response(file.text, { status: 200, headers: headers('application/json; charset=utf-8', { 'Content-Disposition': `attachment; filename="${file.name}"` }) })
    }
    if ((hit = /^\/group\/([0-9a-f]{16})$/.exec(p))) {
      if (m === 'GET') {
        const got = await there.page(reader, { kind: 'group', id: hit[1] })
        if (!got.view) throw new HttpError(404, missing)
        return html(200, groupPage(got.view, { ...opts, csrf: got.csrf }))
      }
      if (m === 'POST') return await act(request, url, there, reader, { kind: 'group', id: hit[1] })
    }
    if ((hit = /^\/report\/(R-[0-9A-Z]{5})$/.exec(p)) && NUMBER_RE.test(hit[1])) {
      if (m === 'GET') {
        const got = await there.page(reader, { kind: 'report', number: hit[1] })
        if (!got.view) throw new HttpError(404, missing)
        return html(200, reportPage(got.view, { ...opts, csrf: got.csrf }))
      }
      if (m === 'POST') return await act(request, url, there, reader, { kind: 'report', number: hit[1] })
    }
    throw new HttpError(404, 'Nothing here.')
  } catch (err) {
    if (!(err instanceof HttpError)) throw err
    return html(err.status, problemPage(err.message, { base: READ }))
  }
}

// Mark read / Mark fixed / Delete, or a row's Show / Leave out, from a form on the reading page.
async function act(request, url, there, reader, target) {
  // A form sent from another site is turned away at once (its token would be wrong anyway).
  const origin = request.headers.get('origin'), site = request.headers.get('sec-fetch-site')
  if ((origin !== null && origin !== url.origin) || (site !== null && site !== 'same-origin')) throw new HttpError(403, FORM_EXPIRED)
  if (!isFormType(request.headers.get('content-type'))) throw new HttpError(400, 'Send the form from the page.')
  const got = await readUpTo(request, LIMITS.smallBytes)
  if (got.tooLarge) throw tooLarge()
  const form = new URLSearchParams(new TextDecoder().decode(got.bytes))
  const fields = Object.fromEntries(['do', 'sure', 'version', 'csrf'].map(name => [name, form.get(name)]))
  const done = await there.act(reader, target, fields)
  if (done.error) throw new HttpError(done.status, done.error)
  return seeOther(READ + done.to)
}

// ---------- The Durable Object that holds the reports ----------

export const SCHEMA = [
  `CREATE TABLE IF NOT EXISTS reports (
    number TEXT PRIMARY KEY, received TEXT NOT NULL, grp TEXT NOT NULL, state TEXT NOT NULL, fixed_in TEXT,
    key_hash TEXT NOT NULL, kind TEXT NOT NULL, app_id TEXT NOT NULL, app_name TEXT NOT NULL, app_version TEXT NOT NULL,
    signal TEXT, problem_kind TEXT, sent_by TEXT NOT NULL, zirah TEXT NOT NULL, arch TEXT NOT NULL, body TEXT NOT NULL)`,
  'CREATE INDEX IF NOT EXISTS reports_by_group ON reports (grp)',
  'CREATE INDEX IF NOT EXISTS reports_by_age ON reports (received)',
  // "count": how many reports there are (so the limit costs one row to read, not all of them);
  // "form": the secret that signs the reading page's forms.
  'CREATE TABLE IF NOT EXISTS meta (name TEXT PRIMARY KEY, value)',
  "INSERT OR IGNORE INTO meta (name, value) VALUES ('count', 0)",
  // The rows for the public list of computers (rules.mjs, "The public list"): apart from the
  // reports, and holding nothing but what the list shows, the state and the key's hash (a
  // shown row outlives its report, and only the key removes it)
  `CREATE TABLE IF NOT EXISTS computers (
    number TEXT PRIMARY KEY, state TEXT NOT NULL, made TEXT NOT NULL, maker TEXT NOT NULL, model TEXT NOT NULL,
    cpu TEXT NOT NULL, gpu TEXT NOT NULL, wifi TEXT NOT NULL, zirah TEXT NOT NULL, arch TEXT NOT NULL, parts TEXT NOT NULL,
    key_hash TEXT NOT NULL)`,
  'CREATE INDEX IF NOT EXISTS computers_by_state ON computers (state, made)',
]

const INSERT = `INSERT INTO reports (number, received, grp, state, fixed_in, key_hash, kind, app_id, app_name, app_version,
  signal, problem_kind, sent_by, zirah, arch, body) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`

// The record (rules.mjs's makeRecord) as a row: the body as it came, and beside it the
// fields the reading page lists, so a list needs no report text.
const rowOf = (r, body) => [r.number, r.received, r.group, r.state, r.fixedIn, r.keyHash, body.kind, body.app.id,
  body.app.name, body.app.version, body.signal ?? null, body.problemKind ?? null, body.sentBy, body.zirah, body.arch, JSON.stringify(body)]

// A row as the report page and a download show it.
const reportOf = r => ({ number: r.number, received: r.received, ...JSON.parse(r.body), group: r.grp, state: r.state, fixedIn: r.fixed_in })

// (a check's maker and model come out of its body: json_extract, so a list reads no report text)
const sampleOf = r => ({
  app: { id: r.app_id, name: r.app_name }, kind: r.kind, signal: r.signal ?? undefined, problemKind: r.problem_kind ?? undefined,
  ...(r.kind === 'check' && { check: { computer: { maker: r.maker ?? '', model: r.model ?? '' } } }),
})

const INSERT_ROW = `INSERT INTO computers (number, state, made, maker, model, cpu, gpu, wifi, zirah, arch, parts, key_hash)
  VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`
const rowValues = w => [w.number, w.state, w.made, w.maker, w.model, w.cpu, JSON.stringify(w.gpu), w.wifi, w.zirah, w.arch, JSON.stringify(w.parts), w.keyHash]
// A row of the list as it is kept (rules.mjs's listRow, without the key's hash)
const listedOf = r => ({ number: r.number, state: r.state, made: r.made, maker: r.maker, model: r.model, cpu: r.cpu,
  gpu: JSON.parse(r.gpu), wifi: r.wifi, zirah: r.zirah, arch: r.arch, parts: JSON.parse(r.parts) })
// What goes with a report that goes, unless it's on the list (rules.mjs's rowStays)
const ROWS_OF = where => `DELETE FROM computers WHERE state != 'shown' AND number IN (SELECT number FROM reports WHERE ${where})`

// An error meant for the sender becomes an answer; any other one goes on up.
function fault(err) {
  if (err instanceof HttpError) return { status: err.status, json: { error: err.message } }
  throw err
}

export class Reports extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env)
    this.sql = ctx.storage.sql
    // Memory only: gone when the object sleeps, and never written anywhere.
    this.reportFlood = makeFloodCounter(() => Date.now(), LIMITS.reportsPerHour)
    this.askFlood = makeFloodCounter(() => Date.now(), LIMITS.statusPerHour)
    this.alarmAt = null
    this.formKey = null
    this.listText = null // the public list as it was last given, until a row changes
    ctx.blockConcurrencyWhile(async () => {
      for (const statement of SCHEMA) this.sql.exec(statement)
      await this.#purge() // as receiver.mjs does when it starts
    })
  }

  // POST /v1/reports. got: what jsonBody() read.
  async report(home, got) {
    try {
      if (!await this.reportFlood.take(home)) {
        return { status: 429, json: { error: 'too many reports from here; try again in an hour' }, headers: { 'Retry-After': '3600' } }
      }
      const body = jsonFrom(got)
      const problem = checkReport(body)
      if (problem) return { status: 400, json: { error: problem } }
      const key = newKey()
      const [keyHash, group] = await Promise.all([hashKey(key), groupOf(body)])
      // From here on nothing waits until the row is in, so no other request comes in between.
      if (this.#count() >= LIMITS.maxReports) return { status: 503, json: { error: 'the receiver is full; try again later' } }
      // (never a number a shown row still has, whose report is gone)
      const now = Date.now()
      const r = makeRecord(newNumber(n => this.#has(n) || this.#hasRow(n)), now, body, keyHash, group)
      this.ctx.storage.transactionSync(() => {
        this.sql.exec(INSERT, ...rowOf(r, body))
        // A check with the second tick: its row for the list, waiting for the reader
        if (wantsRow(body)) this.sql.exec(INSERT_ROW, ...rowValues(listRow(r.number, now, body, keyHash)))
        this.#add(1)
      })
      await this.#alarmBy(expiresAt(r.received))
      return { status: 201, json: { number: r.number, key } }
    } catch (err) { return fault(err) }
  }

  // POST /v1/status.
  async status(home, got) {
    try {
      if (!await this.askFlood.take(home)) {
        return { status: 429, json: { error: 'too many questions from here; try again in an hour' }, headers: { 'Retry-After': '3600' } }
      }
      const body = jsonFrom(got)
      const problem = checkStatusAsk(body)
      if (problem) return { status: 400, json: { error: problem } }
      const found = new Map()
      if (body.numbers.length) {
        const marks = body.numbers.map(() => '?').join(', ')
        for (const r of this.sql.exec(`SELECT number, state, fixed_in FROM reports WHERE number IN (${marks})`, ...body.numbers)) {
          found.set(r.number, { state: r.state, fixedIn: r.fixed_in })
        }
      }
      const statuses = {}
      for (const number of body.numbers) statuses[number] = statusOf(found.get(number))
      return { status: 200, json: { statuses } }
    } catch (err) { return fault(err) }
  }

  // DELETE /v1/reports/N with "Authorization: Key …": the report, and its row on the list
  // (a shown row is still there when its report is gone: its key removes it then too).
  async remove(number, authorization) {
    const given = keyFromHeader(authorization)
    const row = NUMBER_RE.test(number)
      ? this.sql.exec('SELECT key_hash FROM reports WHERE number = ?', number).toArray()[0] ?? this.sql.exec('SELECT key_hash FROM computers WHERE number = ?', number).toArray()[0]
      : undefined
    // the same answer for a wrong key and an unknown number
    if (!await keyMatches(given, row?.key_hash) || !row) return { status: 404, json: { error: 'not found' } }
    this.ctx.storage.transactionSync(() => {
      if (this.#has(number)) { this.sql.exec('DELETE FROM reports WHERE number = ?', number); this.#add(-1) }
      if (this.#hasRow(number)) { this.sql.exec('DELETE FROM computers WHERE number = ?', number); this.listText = null }
    })
    return { status: 204 }
  }

  // GET /v1/computers: the shown rows, newest first, as the website reads them. Kept in
  // memory until a row changes, so the list costs no reading while it stays the same.
  async listed() {
    if (this.listText === null) {
      const rows = this.sql.exec(`SELECT number, state, made, maker, model, cpu, gpu, wifi, zirah, arch, parts FROM computers
        WHERE state = 'shown' ORDER BY made DESC, number LIMIT ?`, LIST.rows).toArray()
      this.listText = JSON.stringify({ format: 1, computers: rows.map(r => publicRow(listedOf(r))) })
    }
    return { text: this.listText }
  }

  // What a reading page shows, and the reader's form token. The Worker checked the reader.
  async page(reader, want) {
    const csrf = await this.#formToken(reader)
    if (want.kind === 'groups') return { csrf, view: this.#groups(want) }
    if (want.kind === 'group') return { csrf, view: this.#group(want.id) }
    if (want.kind === 'report' && NUMBER_RE.test(want.number)) return { csrf, view: this.#report(want.number) }
    if (want.kind === 'computers') return { csrf, view: this.#computers() }
    return { csrf, view: null }
  }

  // Reports as one file for the reader (the Worker checked the reader), newest first.
  async download(picked, now) {
    const cols = 'SELECT number, received, grp, state, fixed_in, body FROM reports'
    let rows
    if (picked.all) rows = this.sql.exec(`${cols} ORDER BY received DESC, number`).toArray()
    else {
      // (a few at a time: SQLite takes only so many ? in one statement)
      const found = new Map()
      for (const [column, values] of [['grp', picked.groups], ['number', picked.reports]]) {
        for (let i = 0; i < values.length; i += 50) {
          const some = values.slice(i, i + 50)
          for (const r of this.sql.exec(`${cols} WHERE ${column} IN (${some.map(() => '?').join(',')})`, ...some)) found.set(r.number, r)
        }
      }
      rows = [...found.values()].sort((a, b) => b.received.localeCompare(a.received) || a.number.localeCompare(b.number))
    }
    return downloadFile(rows.map(reportOf), { now, picked })
  }

  // A reader's action: { to } (where to go next, under /read) or { status, error }.
  async act(reader, target, fields) {
    if (!sameText(fields.csrf ?? '', await this.#formToken(reader))) return { status: 403, error: FORM_EXPIRED }
    const form = { get: name => fields[name] ?? null }
    try {
      if (target.kind === 'report' && NUMBER_RE.test(target.number)) {
        const r = this.sql.exec('SELECT grp FROM reports WHERE number = ?', target.number).toArray()[0]
        if (!r) throw new HttpError(404, 'That report is gone.')
        const plan = planAction(form)
        this.#change('number = ?', target.number, changeFor(plan, true))
        if (plan.what !== 'delete') return { to: `/report/${target.number}` }
        return { to: this.#inGroup(r.grp) ? `/group/${r.grp}` : '/' }
      }
      if (target.kind === 'group' && /^[0-9a-f]{16}$/.test(target.id)) {
        if (!this.#inGroup(target.id)) throw new HttpError(404, 'That group is gone.')
        const plan = planAction(form)
        this.#change('grp = ?', target.id, changeFor(plan, false))
        return { to: plan.what === 'delete' ? '/' : `/group/${target.id}` }
      }
      if (target.kind === 'computer' && NUMBER_RE.test(target.number)) {
        if (!this.#hasRow(target.number)) throw new HttpError(404, 'That computer is gone from the list.')
        const state = planRowAction(form)
        this.ctx.storage.transactionSync(() => {
          // Left out with its report gone: nothing keeps it any more
          if (state === 'left-out' && !this.#has(target.number)) this.sql.exec('DELETE FROM computers WHERE number = ?', target.number)
          else this.sql.exec('UPDATE computers SET state = ? WHERE number = ?', state, target.number)
        })
        this.listText = null
        return { to: '/computers' }
      }
      throw new HttpError(404, 'Nothing here.')
    } catch (err) {
      if (err instanceof HttpError) return { status: err.status, error: err.message }
      throw err
    }
  }

  // The alarm: 90 days after the oldest report came.
  async alarm() { await this.#purge() }

  // ----- inside -----

  #count() { return this.sql.exec("SELECT value FROM meta WHERE name = 'count'").one().value }
  #add(n) { this.sql.exec("UPDATE meta SET value = value + ? WHERE name = 'count'", n) }
  #has(number) { return this.sql.exec('SELECT 1 AS here FROM reports WHERE number = ?', number).toArray().length > 0 }
  #hasRow(number) { return this.sql.exec('SELECT 1 AS here FROM computers WHERE number = ?', number).toArray().length > 0 }
  #inGroup(id) { return this.sql.exec('SELECT COUNT(*) AS n FROM reports WHERE grp = ?', id).one().n }

  // Deletes what has expired, then sets the alarm for the next one.
  async #purge() {
    const cutoff = oldestKept(Date.now())
    const removed = this.ctx.storage.transactionSync(() => {
      const n = this.sql.exec('SELECT COUNT(*) AS n FROM reports WHERE received < ?', cutoff).one().n
      if (n) {
        this.sql.exec(ROWS_OF('received < ?'), cutoff) // their rows go too, unless on the list
        this.sql.exec('DELETE FROM reports WHERE received < ?', cutoff)
        this.#add(-n)
      }
      return n
    })
    if (removed) console.log(`receiver: removed ${removed} report(s) older than ${LIMITS.keepDays} days`)
    const oldest = this.sql.exec('SELECT MIN(received) AS oldest FROM reports').one().oldest
    this.alarmAt = oldest ? expiresAt(oldest) : null
    if (await this.ctx.storage.getAlarm() !== this.alarmAt) {
      if (this.alarmAt) await this.ctx.storage.setAlarm(this.alarmAt)
      else await this.ctx.storage.deleteAlarm()
    }
    return removed
  }

  async #alarmBy(at) {
    if (this.alarmAt !== null && this.alarmAt <= at) return
    this.alarmAt = at
    await this.ctx.storage.setAlarm(at)
  }

  // Applies a change from rules.mjs's changeFor() to the reports `where` picks.
  #change(where, value, change) {
    this.ctx.storage.transactionSync(() => {
      if (change.remove) {
        const n = this.sql.exec(`SELECT COUNT(*) AS n FROM reports WHERE ${where}`, value).one().n
        this.sql.exec(ROWS_OF(where), value) // their rows go too, unless on the list
        this.sql.exec(`DELETE FROM reports WHERE ${where}`, value)
        this.#add(-n)
      } else if (change.onlyFrom) {
        this.sql.exec(`UPDATE reports SET state = ?, fixed_in = ? WHERE ${where} AND state = ?`, change.state, change.fixedIn, value, change.onlyFrom)
      } else {
        this.sql.exec(`UPDATE reports SET state = ?, fixed_in = ? WHERE ${where}`, change.state, change.fixedIn, value)
      }
    })
  }

  async #formToken(reader) {
    if (!this.formKey) {
      let row = this.sql.exec("SELECT value FROM meta WHERE name = 'form'").toArray()[0]
      if (!row) {
        this.sql.exec("INSERT OR IGNORE INTO meta (name, value) VALUES ('form', ?)", b64url(randomBytes(32)))
        row = this.sql.exec("SELECT value FROM meta WHERE name = 'form'").one()
      }
      this.formKey = crypto.subtle.importKey('raw', fromB64url(row.value), { name: 'HMAC', hash: 'SHA-256' }, false, ['sign'])
    }
    return b64url(await crypto.subtle.sign('HMAC', await this.formKey, new TextEncoder().encode(`form|${reader}`)))
  }

  // The groups page: SQLite does the counting, so a page costs little time even when full.
  #groups({ app = '', state = '' }) {
    const apps = this.sql.exec('SELECT app_id, app_name, MAX(received) AS newest FROM reports GROUP BY app_id ORDER BY newest DESC, app_id')
      .toArray().map(r => [r.app_id, r.app_name])
    const where = app ? 'WHERE app_id = ?' : ''
    const having = STATES.includes(state) ? 'HAVING SUM(state = ?) > 0' : ''
    const args = [...(where ? [app] : []), ...(having ? [state] : [])]
    // (one MAX: SQLite takes the other columns from the newest report of each group)
    const select = `SELECT grp, COUNT(*) AS n, MAX(received) AS newest, SUM(state = 'sent') AS n_sent, SUM(state = 'read') AS n_read,
      SUM(state = 'fixed') AS n_fixed, app_id, app_name, kind, signal, problem_kind,
      CASE WHEN kind = 'check' THEN json_extract(body, '$.check.computer.maker') END AS maker,
      CASE WHEN kind = 'check' THEN json_extract(body, '$.check.computer.model') END AS model FROM reports ${where} GROUP BY grp ${having}`
    const rows = this.sql.exec(`${select} ORDER BY newest DESC, grp LIMIT ?`, ...args, PAGE_ROWS + 1).toArray()
    const hidden = rows.length > PAGE_ROWS ? this.sql.exec(`SELECT COUNT(*) AS n FROM (${select})`, ...args).one().n - PAGE_ROWS : 0
    const shown = rows.slice(0, PAGE_ROWS).map(r => ({
      id: r.grp, count: r.n, newest: r.newest, counts: { sent: r.n_sent, read: r.n_read, fixed: r.n_fixed }, sample: sampleOf(r),
    }))
    return {
      apps, shown, hidden, app, state,
      totalReports: this.#count(),
      totalGroups: this.sql.exec('SELECT COUNT(DISTINCT grp) AS n FROM reports').one().n,
      computers: this.#rowCounts(),
    }
  }

  #rowCounts() {
    const counts = Object.fromEntries(ROW_STATES.map(s => [s, 0]))
    for (const r of this.sql.exec('SELECT state, COUNT(*) AS n FROM computers GROUP BY state')) counts[r.state] = r.n
    return counts
  }

  // The rows for the list, by state, newest first (at most a page of each)
  #computers() {
    const view = { counts: this.#rowCounts() }
    for (const state of ROW_STATES) {
      view[state] = this.sql.exec(`SELECT number, state, made, maker, model, cpu, gpu, wifi, zirah, arch, parts,
        EXISTS (SELECT 1 FROM reports WHERE reports.number = computers.number) AS report
        FROM computers WHERE state = ? ORDER BY made DESC, number LIMIT ?`, state, PAGE_ROWS)
        .toArray().map(r => ({ ...listedOf(r), report: Boolean(r.report) }))
    }
    return view
  }

  #group(id) {
    const counts = { sent: 0, read: 0, fixed: 0 }
    let total = 0
    for (const r of this.sql.exec('SELECT state, COUNT(*) AS n FROM reports WHERE grp = ? GROUP BY state', id)) { counts[r.state] = r.n; total += r.n }
    if (!total) return null
    const newest = 'ORDER BY received DESC, number LIMIT ?'
    const reports = this.sql.exec(`SELECT number, received, state, fixed_in, app_version, zirah, arch, sent_by FROM reports WHERE grp = ? ${newest}`, id, PAGE_ROWS)
      .toArray().map(r => ({
        number: r.number, received: r.received, app: { version: r.app_version }, zirah: r.zirah, arch: r.arch, sentBy: r.sent_by, state: r.state, fixedIn: r.fixed_in,
      }))
    const s = this.sql.exec(`SELECT app_id, app_name, kind, signal, problem_kind, body FROM reports WHERE grp = ? ${newest}`, id, 1).one()
    const b = JSON.parse(s.body)
    return { id, sample: { ...sampleOf(s), frames: b.frames, ...(b.check && { check: b.check }) }, counts, reports, total }
  }

  #report(number) {
    const r = this.sql.exec('SELECT number, received, grp, state, fixed_in, body FROM reports WHERE number = ?', number).toArray()[0]
    return r ? reportOf(r) : null
  }
}
