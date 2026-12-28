// SPDX-License-Identifier: GPL-3.0-or-later
// The coat for Cloudflare (worker.js): its front and its Durable Object, with stand-ins for
// Cloudflare's parts (stand-ins.mjs): SQLite storage, the alarm, the rate limiter, RPC and an
// Access team whose key pair is made here. No network: the only fetch the Worker may make is
// to the team's certs, and the stand-in answers that. Run: node --test src/problems/receiver/

import { test } from 'node:test'
import assert from 'node:assert/strict'
import crypto from 'node:crypto'
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { loadWorker, makeNamespace, makeLimiter, makeTeam } from './stand-ins.mjs'
import { NUMBER_RE, MINUTE, HOUR, DAY, checkReport, groupOf, expiresAt, toMinute } from './rules.mjs'
import { SECURITY_HEADERS } from './pages.mjs'

const HERE = path.dirname(fileURLToPath(import.meta.url))
const { default: worker, Reports, READ } = await loadWorker()

// A clock the tests move (the Worker, the object and Access all read Date.now)
let clock = Date.parse('2026-12-21T12:00:30Z')
Date.now = () => clock

// Everything printed, to check later that no address or report text was
const printed = []
for (const name of ['log', 'info', 'warn', 'error', 'debug']) {
  const original = console[name]
  console[name] = (...args) => { printed.push(args.join(' ')); original(...args) }
}

// The Access team, and the only fetch there is
const team = await makeTeam({ now: () => Date.now() })
globalThis.fetch = team.fetch

const sha256 = text => crypto.createHash('sha256').update(text).digest('hex')
const crash = (over = {}) => ({
  format: 1, kind: 'crash', sentBy: 'person', app: { id: 'org.zirah.Paint', name: 'Paint', version: '0.9.6' },
  signal: 'SIGSEGV', frames: ['QImage::transformed', 'Paint::rotate', 'Canvas::apply', 'main'],
  zirah: '0.9.6', arch: 'arm64', text: 'Paint closed while turning a picture.', ...over,
})
const problem = (over = {}) => ({
  format: 1, kind: 'problem', sentBy: 'person', app: { id: 'org.zirah.Files', name: 'Files', version: '0.9.6' },
  problemKind: 'too-slow', zirah: '0.9.6', arch: 'x86-64', text: 'Opening a big folder takes a minute.', ...over,
})
const NOT_FOR_YOU = 'This page is only for the reader of the reports, signed in through Cloudflare Access.\n'

// Every address used, every storage and every door, for the privacy check at the end
const usedAddresses = new Set(), storages = [], doors = []
let nextAddress = 1

// A Cloudflare account with the Worker on it. vars: wrangler.toml's [vars] and secrets.
function cloud(vars = {}) {
  const env = { HOST: 'reports.zirah.org', ACCESS_TEAM: team.team, ACCESS_AUD: team.aud, JURISDICTION: 'eu', READERS: 'reader@example.org' }
  for (const [k, v] of Object.entries(vars)) if (v === undefined) delete env[k]; else env[k] = v
  env.REPORTS = makeNamespace(Reports, env)
  env.REPORT_DOOR ??= makeLimiter()
  env.ASK_DOOR ??= makeLimiter()
  doors.push(env.REPORT_DOOR, env.ASK_DOOR)
  const object = () => { const o = env.REPORTS.only(); if (!storages.includes(o.storage)) storages.push(o.storage); return o }

  async function call(pathname, { method = 'GET', body, headers = {}, address, base = 'https://reports.zirah.org' } = {}) {
    address ??= `198.51.100.${nextAddress++ % 250}`
    usedAddresses.add(address)
    const init = { method, headers: { 'cf-connecting-ip': address, ...headers } }
    if (body !== undefined) {
      init.body = typeof body === 'string' || body instanceof Uint8Array || body instanceof ReadableStream ? body : JSON.stringify(body)
      if (!Object.keys(headers).some(h => h.toLowerCase() === 'content-type')) init.headers['content-type'] = 'application/json'
      if (body instanceof ReadableStream) init.duplex = 'half'
    }
    const res = await worker.fetch(new Request(base + pathname, init), env)
    const text = await res.text()
    let json = null
    try { json = JSON.parse(text) } catch { /* not JSON */ }
    return { status: res.status, text, json, headers: res.headers, location: res.headers.get('location') }
  }
  const send = (body, opts) => call('/v1/reports', { method: 'POST', body, ...opts })
  const ask = (numbers, opts) => call('/v1/status', { method: 'POST', body: { numbers }, ...opts })
  const statuses = async numbers => (await ask(numbers)).json.statuses
  const del = (number, auth, opts) => call(`/v1/reports/${number}`, { method: 'DELETE', headers: auth ? { Authorization: auth } : {}, ...opts })
  // The reader, through Access: a good token unless told otherwise; forms from the page itself
  async function read(pathname, { token, form, headers = {}, ...opts } = {}) {
    token ??= await team.token()
    const h = { ...(token && { 'cf-access-jwt-assertion': token }), ...headers }
    if (form) h['content-type'] ??= 'application/x-www-form-urlencoded'
    if (form) h.origin ??= 'https://reports.zirah.org'
    if (form) h['sec-fetch-site'] ??= 'same-origin'
    return call(pathname, { method: form ? 'POST' : 'GET', headers: h, body: form ? new URLSearchParams(form).toString() : undefined, ...opts })
  }
  return { env, object, call, send, ask, statuses, del, read }
}

const rowsOf = o => o.storage.db.prepare('SELECT * FROM reports ORDER BY received, number').all()
const countOf = o => o.storage.db.prepare("SELECT value FROM meta WHERE name = 'count'").get().value
const csrfOf = page => /name="csrf" value="([^"]+)"/.exec(page.text)?.[1]

// ---------- POST /v1/reports ----------

test('a good report goes into the one object, kept as the Node coat keeps it', async () => {
  const c = cloud()
  const res = await c.send(crash())
  assert.equal(res.status, 201)
  assert.match(res.json.number, NUMBER_RE)
  assert.match(res.json.key, /^[A-Za-z0-9_-]{43}$/)
  assert.deepEqual(Object.keys(res.json).sort(), ['key', 'number'])
  for (const [name, value] of Object.entries(SECURITY_HEADERS)) assert.equal(res.headers.get(name), value)
  assert.equal(res.headers.get('content-type'), 'application/json; charset=utf-8')

  const o = c.object()
  assert.equal(String(o.id), 'eu:reports', 'one object, named "reports", kept in the EU')
  const [row] = rowsOf(o)
  assert.equal(row.number, res.json.number)
  assert.equal(row.received, '2026-12-21T12:00Z', 'to the minute')
  assert.equal(row.key_hash, sha256(res.json.key))
  assert.equal(row.grp, await groupOf(crash()))
  assert.deepEqual([row.state, row.fixed_in], ['sent', null])
  assert.deepEqual(JSON.parse(row.body), crash())
  assert.ok(!o.storage.dump().includes(res.json.key), 'the key itself is never stored')
  assert.equal(countOf(o), 1)
  assert.equal(o.storage.alarm, expiresAt('2026-12-21T12:00Z'), 'the alarm for its 90 days is set')

  const without = cloud({ JURISDICTION: '' })
  assert.equal((await without.send(problem())).status, 201)
  assert.equal(String(without.object().id), ':reports', 'no JURISDICTION: wherever Cloudflare puts it')
})

test('anything outside the rules gets 400 with the same words as receiver.mjs, and nothing is stored', async () => {
  const c = cloud()
  const bad = [[1, 2], crash({ extra: true }), crash({ sentBy: 'itself' }), crash({ format: '1' }), crash({ signal: 'SIGHUP' }),
    crash({ frames: Array(33).fill('f') }), crash({ text: 'x'.repeat(60_001) }), crash({ text: 'a\ud800b' }), problem({ signal: 'SIGSEGV' })]
  for (const body of bad) {
    const res = await c.send(body)
    assert.equal(res.status, 400)
    assert.equal(res.json.error, checkReport(JSON.parse(JSON.stringify(body))))
  }
  assert.deepEqual((await c.send('{"format":1,')).json, { error: 'the body is not valid JSON' })
  assert.equal((await c.send(new Uint8Array([0x7b, 0xff, 0x7d]))).status, 400, 'not UTF-8')
  assert.deepEqual(await c.send(JSON.stringify(crash()), { headers: { 'Content-Type': 'text/plain' } }).then(r => [r.status, r.json]), [415, { error: 'send application/json' }])
  assert.equal(countOf(c.object()), 0)
  assert.deepEqual(rowsOf(c.object()), [])
})

test('a body over 64 KB gets 413, from its Content-Length or as soon as the stream goes over', async () => {
  const c = cloud()
  const said = await c.send('x', { headers: { 'content-type': 'application/json', 'content-length': '100000' } })
  assert.deepEqual([said.status, said.json], [413, { error: 'the body is too large' }])
  let pulled = 0
  const endless = new ReadableStream({ pull(ctl) { pulled++; ctl.enqueue(new Uint8Array(16 * 1024).fill(32)) } })
  const streamed = await c.send(endless)
  assert.equal(streamed.status, 413)
  assert.ok(pulled <= 6, `it stopped reading (${pulled} pieces)`)
  const justFits = JSON.stringify(crash({ text: 'y'.repeat(60_000) }))
  assert.ok(Buffer.byteLength(justFits) <= 64 * 1024)
  assert.equal((await c.send(justFits)).status, 201)
  assert.equal((await c.ask(['R-00000'], { headers: { 'content-length': String(9 * 1024) } })).status, 413, 'status questions: at most 8 KB')
})

test('reports are grouped as receiver.mjs groups them', async () => {
  const c = cloud()
  const groupOfSent = async body => rowsOf(c.object()).find(r => r.number === (body.number))?.grp
  const sent = []
  for (const body of [crash(), crash({ frames: [...crash().frames.slice(0, 3), 'other'] }), crash({ signal: 'SIGABRT' }), problem(), problem({ text: 'again' })]) {
    sent.push((await c.send(body)).json.number)
  }
  const g = Object.fromEntries(rowsOf(c.object()).map(r => [r.number, r.grp]))
  assert.equal(g[sent[0]], g[sent[1]])
  assert.notEqual(g[sent[0]], g[sent[2]])
  assert.equal(g[sent[3]], g[sent[4]])
  assert.equal(g[sent[3]], await groupOf(problem()))
  assert.equal(await groupOfSent({}), undefined)
})

// ---------- Flood limits ----------

test('at most 20 reports per address an hour, counted in the object; IPv6 by /64', async () => {
  const c = cloud()
  for (let i = 0; i < 20; i++) assert.equal((await c.send(crash(), { address: '203.0.113.50' })).status, 201)
  const blocked = await c.send(crash(), { address: '203.0.113.50' })
  assert.deepEqual([blocked.status, blocked.json.error, blocked.headers.get('retry-after')], [429, 'too many reports from here; try again in an hour', '3600'])
  assert.equal((await c.send(crash(), { address: '203.0.113.51' })).status, 201, 'other addresses are not blocked')
  for (let i = 0; i < 20; i++) assert.equal((await c.send(problem(), { address: `2001:db8:5:6::${i + 1}` })).status, 201)
  assert.equal((await c.send(problem(), { address: '2001:db8:5:6:ffff::1' })).status, 429, 'the same /64 is one home')
  assert.equal((await c.send(problem(), { address: '2001:db8:5:7::1' })).status, 201)
  clock += HOUR
  assert.equal((await c.send(crash(), { address: '203.0.113.50' })).status, 201, 'counts are gone after the hour')
  // When Cloudflare lets the object sleep, its memory goes, and the counts with it (README.md says so)
  for (let i = 0; i < 19; i++) await c.send(crash(), { address: '203.0.113.52' })
  c.object().nap()
  assert.equal((await c.send(crash(), { address: '203.0.113.52' })).status, 201)
})

test('at the door: Cloudflare’s rate limiter is told only an hourly code, never the address', async () => {
  const c = cloud({ REPORT_DOOR: makeLimiter(3), ASK_DOOR: makeLimiter(2) })
  for (let i = 0; i < 3; i++) assert.equal((await c.send(crash(), { address: '203.0.113.70' })).status, 201)
  const blocked = await c.send(crash(), { address: '203.0.113.70' })
  assert.deepEqual([blocked.status, blocked.json.error, blocked.headers.get('retry-after')], [429, 'too many reports from here; try again later', '60'])
  assert.equal(countOf(c.object()), 3, 'the object never saw the fourth')
  const keys = c.env.REPORT_DOOR.keys
  assert.ok(keys.every(k => /^[A-Za-z0-9_-]{43}$/.test(k) && !k.includes('203.0.113')))
  assert.equal(new Set(keys).size, 1, 'the same code for the same home within the hour')
  // status questions and deletions share the other door
  assert.equal((await c.ask([], { address: '203.0.113.70' })).status, 200)
  assert.equal((await c.del('R-00000', 'Key x', { address: '203.0.113.70' })).status, 404)
  assert.equal((await c.ask([], { address: '203.0.113.70' })).status, 429)
  assert.equal((await c.del('R-00000', 'Key x', { address: '203.0.113.70' })).status, 429)
  clock += HOUR
  c.env.REPORT_DOOR.reset()
  await c.send(crash(), { address: '203.0.113.70' })
  assert.notEqual(keys.at(-1), keys[0], 'a new hour, a new salt, a new code')
})

// ---------- POST /v1/status ----------

test('status gives only the state, and "gone" for unknown or deleted numbers', async () => {
  const c = cloud()
  const one = (await c.send(crash())).json
  const two = (await c.send(crash())).json
  assert.equal((await c.del(two.number, `Key ${two.key}`)).status, 204)
  assert.deepEqual(await c.statuses([one.number, two.number, 'R-00000', one.number]), {
    [one.number]: { state: 'sent', fixedIn: null }, [two.number]: { state: 'gone' }, 'R-00000': { state: 'gone' },
  })
  assert.equal((await c.ask(Array(51).fill(one.number))).status, 400)
  assert.deepEqual((await c.ask(['R-ILOU0'])).json, { error: 'numbers look like R-7K3F2' })
  assert.equal((await c.call('/v1/status', { method: 'POST', body: { numbers: [], more: 1 } })).status, 400)
  assert.deepEqual((await c.ask([])).json, { statuses: {} })
  assert.equal((await c.ask(Array(50).fill(one.number))).status, 200)
})

test('at most 120 status questions per address an hour', async () => {
  const c = cloud()
  for (let i = 0; i < 120; i++) assert.equal((await c.ask([], { address: '203.0.113.60' })).status, 200)
  const blocked = await c.ask([], { address: '203.0.113.60' })
  assert.deepEqual([blocked.status, blocked.json.error, blocked.headers.get('retry-after')], [429, 'too many questions from here; try again in an hour', '3600'])
  assert.equal((await c.ask([], { address: '203.0.113.61' })).status, 200)
  clock += HOUR
  assert.equal((await c.ask([], { address: '203.0.113.60' })).status, 200)
})

// ---------- DELETE /v1/reports/N ----------

test('delete needs the right key; a wrong key and an unknown number get the same 404', async () => {
  const c = cloud()
  const { number, key } = (await c.send(crash())).json
  const shape = r => ({ status: r.status, text: r.text })
  const wrongKey = shape(await c.del(number, `Key ${crypto.randomBytes(32).toString('base64url')}`))
  assert.deepEqual(wrongKey, { status: 404, text: '{"error":"not found"}' })
  assert.deepEqual(shape(await c.del('R-00000', `Key ${key}`)), wrongKey)
  assert.deepEqual(shape(await c.del('nonsense', `Key ${key}`)), wrongKey)
  assert.deepEqual(shape(await c.del(number)), wrongKey)
  assert.deepEqual(shape(await c.del(number, `Bearer ${key}`)), wrongKey)
  assert.equal(countOf(c.object()), 1)
  const done = await c.del(number, `Key ${key}`)
  assert.deepEqual(shape(done), { status: 204, text: '' })
  assert.equal(done.headers.get('cache-control'), 'no-store')
  assert.deepEqual(shape(await c.del(number, `Key ${key}`)), wrongKey)
  assert.deepEqual(await c.statuses([number]), { [number]: { state: 'gone' } })
  assert.equal(countOf(c.object()), 0)
  assert.deepEqual(rowsOf(c.object()), [])
})

test('when 10,000 reports are kept, new ones get 503 until some go', async () => {
  const c = cloud()
  const first = (await c.send(crash())).json
  const o = c.object()
  o.storage.db.prepare("UPDATE meta SET value = 10000 WHERE name = 'count'").run()
  assert.deepEqual(await c.send(crash()).then(r => [r.status, r.json]), [503, { error: 'the receiver is full; try again later' }])
  assert.equal((await c.del(first.number, `Key ${first.key}`)).status, 204)
  assert.equal((await c.send(crash())).status, 201, 'one went, one may come')
})

// ---------- 90 days, by the object's alarm ----------

test('reports are deleted 90 days after they came, by the alarm; and when the object starts', async () => {
  const c = cloud()
  const old = (await c.send(crash())).json.number
  const o = c.object()
  const firstAlarm = o.storage.alarm
  clock += 2 * DAY
  const newer = (await c.send(crash())).json.number
  assert.equal(o.storage.alarm, firstAlarm, 'a newer report doesn’t move the alarm')
  clock = firstAlarm // the alarm goes off: 90 days and a minute after the first came
  await o.ring()
  assert.deepEqual(await c.statuses([old, newer]), { [old]: { state: 'gone' }, [newer]: { state: 'sent', fixedIn: null } })
  assert.equal(countOf(o), 1)
  assert.equal(o.storage.alarm, expiresAt(rowsOf(o)[0].received), 'and is set for the next one')
  assert.ok(printed.some(line => line === 'receiver: removed 1 report(s) older than 90 days'))
  clock = o.storage.alarm
  await o.ring()
  assert.deepEqual(rowsOf(o), [])
  assert.equal(o.storage.alarm, null, 'nothing left, no alarm')

  // When the object starts (it slept; its alarm was lost): what is too old goes at once
  const n = (await c.send(problem())).json.number
  o.storage.db.prepare('UPDATE reports SET received = ? WHERE number = ?').run(toMinute(clock - 100 * DAY), n)
  await o.storage.deleteAlarm()
  o.nap()
  assert.deepEqual(await c.statuses([n]), { [n]: { state: 'gone' } })
  assert.equal(countOf(o), 0)
})

// ---------- The reading page: only through Access ----------

const READING = [
  ['GET', '/read'], ['GET', '/read/'], ['GET', '/read/?app=org.zirah.Paint'], ['GET', '/read/group/0123456789abcdef'],
  ['GET', '/read/report/R-00000'], ['POST', '/read/group/0123456789abcdef'], ['POST', '/read/report/R-00000'],
  ['GET', '/read/nothing'], ['PUT', '/read/'], ['DELETE', '/read/report/R-00000'],
  ['GET', '/read/download?all=1'], ['GET', '/read/download?g=0123456789abcdef'], ['GET', '/read/download?r=R-00000'],
]

test('the reading page shows nothing without a good Access token, from the right team, for a reader', async () => {
  const c = cloud()
  const { number } = (await c.send(crash({ text: 'SECRET-REPORT-WORDS' }))).json
  const paths = [...READING, ['GET', `/read/report/${number}`], ['GET', `/read/group/${rowsOf(c.object())[0].grp}`]]
  const s = Math.floor(clock / 1000)
  const tokens = {
    'no token': '',
    'another application': await team.token({ aud: ['0'.repeat(64)] }),
    'another team': await team.token({ iss: 'https://evil.cloudflareaccess.com' }),
    expired: await team.token({ exp: s - 1 }),
    'not a reader': await team.token({ email: 'someone@example.org' }),
    'a service token (no email)': await team.token({ email: undefined, common_name: 'x.access' }),
    'changed after signing': (await team.token()).replace(/\.[^.]+\./, `.${Buffer.from(JSON.stringify(team.claims({ email: 'reader@example.org', exp: s + 99999 }))).toString('base64url')}.`),
  }
  for (const [why, token] of Object.entries(tokens)) {
    for (const [method, p] of paths) {
      const res = await c.read(p, { token, headers: method === 'POST' ? { 'content-type': 'application/x-www-form-urlencoded' } : {}, method })
      assert.equal(res.status, 403, `${why}: ${method} ${p}`)
      assert.equal(res.text, NOT_FOR_YOU)
      assert.ok(!res.text.includes('SECRET') && !res.text.includes(number))
    }
  }
  const good = await team.token()
  const asks = [
    ['no READERS secret', cloud({ READERS: undefined })],
    ['no team set', cloud({ ACCESS_TEAM: '' })],
    ['no AUD set', cloud({ ACCESS_AUD: undefined })],
  ]
  for (const [why, other] of asks) assert.equal((await other.read('/read/', { token: good })).status, 403, why)
  assert.equal((await c.read('/read/', { token: good, base: 'https://zirah-reports.someone.workers.dev' })).status, 403, 'not at a workers.dev address')
  assert.equal((await c.read('/read/', { token: good, base: 'http://reports.zirah.org' })).status, 403, 'not without HTTPS')
  assert.equal((await c.read('/read/', { token: good })).status, 200, 'and with all of it, the page')
})

test('the reading page can’t be reached by another path', async () => {
  const c = cloud()
  await c.send(crash({ text: 'SECRET-REPORT-WORDS' }))
  const odd = ['/READ/', '//read/', '/read%2F', '/%72ead/', '/read./', '/v1/../read/', '/./read/', '/x/../read/', '/read/./', '/read/%2e%2e/',
    '/v1/read/', '/v1/reports/../../read/', '/group/0123456789abcdef', '/report/R-00000', '/sign-in', '/?app=x']
  for (const p of odd) {
    for (const method of ['GET', 'POST']) {
      const res = await c.call(p, { method })
      assert.ok([303, 403, 404].includes(res.status), `${method} ${p}: ${res.status}`)
      assert.ok(!res.text.includes('SECRET') && !res.text.includes('Paint'), `${method} ${p}`)
    }
  }
  // With a good token too, only /read/… is the reading page
  const good = await team.token()
  for (const p of ['/READ/', '//read/', '/%72ead/', '/v1/read/']) assert.notEqual((await c.read(p, { token: good })).status, 200, p)
  assert.deepEqual([(await c.call('/')).status, (await c.call('/')).location], [303, '/read/'])
  assert.equal((await c.call('/robots.txt')).status, 404)
})

test('the reading page through Access: groups, filters, a group, a report; everything escaped', async () => {
  const c = cloud()
  const nasty = crash({
    app: { id: 'org.zirah.Paint', name: '<b>Paint</b>', version: '0.9.6' },
    frames: ['<img src=x onerror=alert(1)>', 'b', 'c'], text: '<script>alert("hi")</script>\nSecond line & more',
  })
  const { number } = (await c.send(nasty)).json
  clock += MINUTE
  await c.send(problem())
  const list = await c.read('/read/')
  assert.equal(list.status, 200)
  for (const [name, value] of Object.entries(SECURITY_HEADERS)) assert.equal(list.headers.get(name), value)
  assert.match(list.text, /2 reports in 2 groups/)
  assert.match(list.text, /&lt;b&gt;Paint&lt;\/b&gt;/)
  assert.match(list.text, /Too slow/)
  assert.match(list.text, /SIGSEGV/)
  assert.match(list.text, /<a href="\/cdn-cgi\/access\/logout">Sign out<\/a>/)
  assert.match(list.text, /action="\/read\/"/)
  assert.ok(list.text.indexOf('Too slow') < list.text.indexOf('SIGSEGV'), 'the newest group first')
  assert.doesNotMatch(list.text, /<b>Paint|<script|<img|\/sign-out/)
  assert.equal((await c.read('/read')).status, 200)

  assert.match((await c.read('/read/?app=org.zirah.Files')).text, /Too slow/)
  assert.doesNotMatch((await c.read('/read/?app=org.zirah.Files')).text, /SIGSEGV<\/td>/)
  assert.match((await c.read('/read/?state=fixed')).text, /No groups match/)
  assert.match((await c.read('/read/?state=sent')).text, /SIGSEGV/)
  assert.match((await c.read('/read/?app=%27%22%3E')).text, /No groups match/)
  assert.match((await cloud().read('/read/')).text, /No reports yet/)

  const group = rowsOf(c.object()).find(r => r.number === number).grp
  const groupPage = await c.read(`/read/group/${group}`)
  assert.equal(groupPage.status, 200)
  assert.match(groupPage.text, new RegExp(`href="/read/report/${number}"`))
  assert.match(groupPage.text, /&lt;img src=x onerror=alert\(1\)&gt;/)
  assert.match(groupPage.text, /org\.zirah\.Paint · crash · 1 report <span class="badge sent">1 sent<\/span>/)
  assert.doesNotMatch(groupPage.text, /<b>Paint|<script|<img/)

  const reportPage = await c.read(`/read/report/${number}`)
  assert.equal(reportPage.status, 200)
  assert.match(reportPage.text, /<pre>&lt;script&gt;alert\(&quot;hi&quot;\)&lt;\/script&gt;\nSecond line &amp; more<\/pre>/)
  assert.match(reportPage.text, /href="\/read\/group\/[0-9a-f]{16}"/)
  assert.doesNotMatch(reportPage.text, /<b>Paint|<script|<img/)
  assert.doesNotMatch(reportPage.text, /key_?hash/i)
  assert.equal((await c.read('/read/report/R-00000')).status, 404)
  assert.equal((await c.read('/read/group/0123456789abcdef')).status, 404)
  assert.equal((await c.read('/read/nothing')).status, 404)
})

test('Mark read, Mark fixed in, Delete — for one report and a whole group, with the form token checked', async () => {
  const c = cloud()
  const a = (await c.send(crash())).json.number
  const b = (await c.send(crash({ text: 'again' }))).json.number
  const solo = (await c.send(problem())).json.number
  const group = rowsOf(c.object()).find(r => r.number === a).grp
  const csrf = csrfOf(await c.read(`/read/report/${a}`))
  assert.match(csrf, /^[A-Za-z0-9_-]{43}$/)
  assert.equal(csrfOf(await c.read(`/read/group/${group}`)), csrf, 'one token for this sign-in')
  assert.equal(csrfOf(await c.read('/read/')), undefined, 'the list has no forms that change anything')
  const states = () => c.statuses([a, b, solo])

  assert.equal((await c.read(`/read/report/${a}`, { form: { do: 'read' } })).status, 403, 'no token')
  assert.equal((await c.read(`/read/report/${a}`, { form: { do: 'read', csrf: 'x'.repeat(43) } })).status, 403)
  const otherSignIn = await team.token({ iat: Math.floor(clock / 1000) - 60 })
  assert.equal((await c.read(`/read/report/${a}`, { token: otherSignIn, form: { do: 'read', csrf } })).status, 403, 'a token is for one sign-in')
  assert.equal((await c.read(`/read/report/${a}`, { form: { do: 'read', csrf }, headers: { origin: 'https://evil.example' } })).status, 403, 'from another site')
  assert.equal((await c.read(`/read/report/${a}`, { form: { do: 'read', csrf }, headers: { 'sec-fetch-site': 'cross-site' } })).status, 403)
  assert.equal((await c.read(`/read/report/${a}`, { form: { do: 'read', csrf }, headers: { 'content-type': 'text/plain' } })).status, 400)
  assert.equal((await c.read(`/read/report/${a}`, { form: { do: 'read', csrf, pad: 'x'.repeat(9000) } })).status, 413)
  assert.equal((await states())[a].state, 'sent')

  assert.equal((await c.read(`/read/report/${a}`, { form: { do: 'read', csrf } })).location, `/read/report/${a}`)
  assert.deepEqual((await states())[a], { state: 'read', fixedIn: null })
  assert.equal((await c.read(`/read/group/${group}`, { form: { do: 'fixed', version: '<0.9.7>', csrf } })).status, 400)
  assert.equal((await c.read(`/read/group/${group}`, { form: { do: 'fixed', version: '0.9.7', csrf } })).location, `/read/group/${group}`)
  assert.deepEqual(await states(), { [a]: { state: 'fixed', fixedIn: '0.9.7' }, [b]: { state: 'fixed', fixedIn: '0.9.7' }, [solo]: { state: 'sent', fixedIn: null } })
  await c.read(`/read/group/${group}`, { form: { do: 'read', csrf } })
  assert.equal((await states())[a].state, 'fixed', 'marking a group read leaves fixed reports alone')
  await c.read(`/read/report/${a}`, { form: { do: 'read', csrf } })
  assert.deepEqual((await states())[a], { state: 'read', fixedIn: null }, 'one report marked read is no longer fixed')

  assert.equal((await c.read(`/read/report/${solo}`, { form: { do: 'delete', csrf } })).status, 400, 'needs the "Yes, delete" tick')
  assert.equal((await c.read(`/read/report/${solo}`, { form: { do: 'burn', csrf } })).status, 400)
  assert.equal((await c.read(`/read/report/${b}`, { form: { do: 'delete', sure: 'yes', csrf } })).location, `/read/group/${group}`, 'its group is still there')
  assert.equal((await c.read(`/read/report/${solo}`, { form: { do: 'delete', sure: 'yes', csrf } })).location, '/read/')
  assert.equal((await c.read(`/read/report/${solo}`, { form: { do: 'read', csrf } })).status, 404)
  assert.equal((await c.read(`/read/group/${group}`, { form: { do: 'delete', sure: 'yes', csrf } })).location, '/read/')
  assert.equal((await c.read(`/read/group/${group}`, { form: { do: 'read', csrf } })).status, 404)
  assert.deepEqual(await states(), { [a]: { state: 'gone' }, [b]: { state: 'gone' }, [solo]: { state: 'gone' } })
  assert.equal(countOf(c.object()), 0)

  // The form secret outlives a nap (forms open in the browser stay good)
  const left = (await c.send(problem())).json.number
  const before = csrfOf(await c.read(`/read/report/${left}`))
  c.object().nap()
  assert.equal(csrfOf(await c.read(`/read/report/${left}`)), before)
  assert.match(before, /^[A-Za-z0-9_-]{43}$/)
})

test('a big group and many groups: the newest 500 are shown, and the page says so', async () => {
  const c = cloud()
  await c.send(crash())
  const o = c.object()
  const [row] = rowsOf(o)
  const insert = o.storage.db.prepare('INSERT INTO reports SELECT ?, ?, grp, state, fixed_in, key_hash, kind, app_id, app_name, app_version, signal, problem_kind, sent_by, zirah, arch, body FROM reports WHERE number = ?')
  const number = i => 'R-' + i.toString(32).toUpperCase().padStart(5, '0').replace(/[ILOU]/g, 'Z')
  const made = new Set([row.number])
  for (let i = 1; made.size < 501; i++) if (!made.has(number(i))) { made.add(number(i)); insert.run(number(i), toMinute(clock - i * MINUTE), row.number) }
  o.storage.db.prepare("UPDATE meta SET value = 501 WHERE name = 'count'").run()
  const page = await c.read(`/read/group/${row.grp}`)
  assert.match(page.text, /501 reports/)
  assert.match(page.text, /The newest 500 of 501\./)
  assert.equal((page.text.match(/href="\/read\/report\//g) ?? []).length, 500)
  // 501 groups
  o.storage.db.prepare("UPDATE reports SET grp = substr(printf('%016x', rowid), 1, 16)").run()
  const list = await c.read('/read/')
  assert.match(list.text, /501 reports in 501 groups/)
  assert.match(list.text, /And 1 older group: pick an app or a state to see them\./)
})

// ---------- What else the front answers ----------

test('the API needs no Access token and ignores one; other /v1 paths get JSON 404s; no CORS', async () => {
  const c = cloud()
  const token = await team.token()
  assert.equal((await c.send(crash(), { headers: { 'cf-access-jwt-assertion': token } })).status, 201)
  assert.equal((await c.send(crash(), { headers: { 'cf-access-jwt-assertion': 'junk' } })).status, 201)
  for (const [method, p] of [['GET', '/v1/reports'], ['GET', '/v1/status'], ['PUT', '/v1/reports/R-00000'], ['POST', '/v1/nothing'], ['OPTIONS', '/v1/reports']]) {
    const res = await c.call(p, { method, headers: { Origin: 'https://evil.example' } })
    assert.deepEqual([res.status, res.json], [404, { error: 'not found' }], `${method} ${p}`)
    assert.equal(res.headers.get('access-control-allow-origin'), null)
  }
  assert.equal((await c.call('/v1')).status, 404)
})

test('an error inside answers 500 with no details, and logs only its kind', async () => {
  const c = cloud()
  await c.send(crash())
  c.object().storage.db.exec('DROP TABLE reports')
  const before = printed.length
  const res = await c.send(crash({ text: 'SHOULD-NOT-BE-LOGGED' }), { address: '192.0.2.250' })
  assert.deepEqual([res.status, res.json], [500, { error: 'something went wrong on the receiver' }])
  assert.equal(printed.length, before + 1)
  assert.match(printed.at(-1), /^receiver: internal error \([A-Za-z_]+\)$/)
  assert.equal((await c.read('/read/')).status, 500)
})

// ---------- A check of a computer, and the public list ----------

const check = (over = {}, inner = {}) => ({
  format: 1, kind: 'check', sentBy: 'person', app: { id: 'org.zirah.Doctor', name: 'Zirah Doctor', version: '0.9.12' },
  zirah: '0.9.12', arch: 'x86-64', text: 'Zirah check · format 1\nCHECK-TEXT-WORDS', ...over,
  check: {
    computer: { maker: 'Acer', model: 'Predator PH16-71', cpu: 'Intel Core i7-13700HX', memory: '16 GB', gpu: ['NVIDIA GeForce RTX 4060 Laptop'], wifi: 'Intel Wi-Fi 6 AX200', chassis: 'laptop' },
    parts: { wifi: 'works', graphics: 'step', fingerprint: 'notyet', printers: 'untried' },
    steps: ['addon:nvidia'], list: true, ...inner,
  },
})
const computersOf = o => o.storage.db.prepare('SELECT * FROM computers ORDER BY number').all().map(r => ({ ...r }))
const listOf = (c, opts = {}) => c.call('/v1/computers', { headers: { Origin: 'https://zirah.org' }, ...opts })

test('a check with the second tick: a waiting row in its own table, Show / Leave out through Access, its key removes both', async () => {
  const c = cloud()
  const sent = await c.send(check())
  assert.equal(sent.status, 201)
  const { number, key } = sent.json
  const o = c.object()
  assert.deepEqual(JSON.parse(rowsOf(o)[0].body).check, check().check, 'the check is kept in its report')
  assert.equal(rowsOf(o)[0].kind, 'check')
  assert.deepEqual(computersOf(o), [{
    number, state: 'waiting', made: new Date(clock).toISOString().slice(0, 7), maker: 'Acer', model: 'Predator PH16-71', cpu: 'Intel Core i7-13700HX',
    gpu: '["NVIDIA GeForce RTX 4060 Laptop"]', wifi: 'Intel Wi-Fi 6 AX200', zirah: '0.9.12', arch: 'x86-64',
    parts: JSON.stringify(check().check.parts), key_hash: rowsOf(o)[0].key_hash,
  }], 'nothing but the row: no text, memory, chassis or steps')
  assert.equal((await c.send(check({}, { list: false }))).status, 201)
  assert.equal(computersOf(o).length, 1, 'no row without the second tick')
  assert.equal(countOf(o), 2)

  let list = await listOf(c)
  assert.deepEqual([list.status, list.json], [200, { format: 1, computers: [] }], 'a waiting row is not public')
  assert.equal(list.headers.get('access-control-allow-origin'), 'https://zirah.org')
  assert.equal(list.headers.get('cache-control'), 'public, max-age=300')
  assert.equal(list.headers.get('content-type'), 'application/json; charset=utf-8')
  assert.equal(list.headers.get('set-cookie'), null)

  const groups = await c.read('/read/')
  assert.match(groups.text, /This computer: Acer Predator PH16-71/)
  assert.match(groups.text, /<a href="\/read\/computers"><b>Computers for the list<\/b><\/a>: 1 waiting to be looked at · 0 on the list · 0 left out/)
  assert.match((await c.read(`/read/report/${number}`)).text, /<th>This computer<\/th><td>Acer Predator PH16-71/)
  assert.equal((await c.read('/read/computers', { token: '' })).status, 403, 'only through Access')
  const page = await c.read('/read/computers')
  assert.equal(page.status, 200)
  assert.match(page.text, new RegExp(`<a href="/read/report/${number}">${number}</a>`))
  const csrf = csrfOf(page)
  assert.equal((await c.read(`/read/computer/${number}`, { form: { do: 'show' } })).status, 403, 'no token')
  assert.equal((await c.read(`/read/computer/${number}`, { form: { do: 'show', csrf }, headers: { origin: 'https://evil.example' } })).status, 403)
  assert.equal((await c.read(`/read/computer/${number}`, { form: { do: 'publish', csrf } })).status, 400)
  assert.equal((await c.read('/read/computer/R-00000', { form: { do: 'show', csrf } })).status, 404)
  assert.equal((await c.read(`/read/computer/${number}`)).status, 404, 'no GET there')
  assert.equal((await listOf(c)).json.computers.length, 0)

  assert.equal((await c.read(`/read/computer/${number}`, { form: { do: 'show', csrf } })).location, '/read/computers')
  list = await listOf(c)
  assert.deepEqual(list.json.computers, [{
    made: new Date(clock).toISOString().slice(0, 7), maker: 'Acer', model: 'Predator PH16-71', cpu: 'Intel Core i7-13700HX',
    gpu: ['NVIDIA GeForce RTX 4060 Laptop'], wifi: 'Intel Wi-Fi 6 AX200', zirah: '0.9.12', arch: 'x86-64', parts: check().check.parts,
  }])
  o.nap()
  assert.deepEqual((await listOf(c)).json, list.json, 'the same after the object slept')
  await c.read(`/read/computer/${number}`, { form: { do: 'leave-out', csrf } })
  assert.deepEqual((await listOf(c)).json.computers, [], 'left out: off the list at once')
  assert.equal(computersOf(o)[0].state, 'left-out')
  await c.read(`/read/computer/${number}`, { form: { do: 'show', csrf } })

  assert.equal((await c.del(number, `Key ${'x'.repeat(43)}`)).status, 404)
  assert.equal((await listOf(c)).json.computers.length, 1)
  assert.equal((await c.del(number, `Key ${key}`)).status, 204)
  assert.deepEqual(computersOf(o), [], 'its key removes the row too')
  assert.deepEqual((await listOf(c)).json.computers, [])
  assert.deepEqual(await c.statuses([number]), { [number]: { state: 'gone' } })
  assert.equal(countOf(o), 1)
})

test('rows outlive their reports only when shown: the alarm, the reader’s Delete; then the key, or Leave out, removes them', async () => {
  const c = cloud()
  const pc = (maker, model) => check({}, { computer: { maker, model } })
  const shown = (await c.send(pc('Acer', 'Swift 3'))).json
  const waiting = (await c.send(pc('Lenovo', 'ThinkPad X13'))).json
  const left = (await c.send(pc('HP', 'EliteBook 840'))).json
  const o = c.object()
  const csrf = csrfOf(await c.read('/read/computers'))
  await c.read(`/read/computer/${shown.number}`, { form: { do: 'show', csrf } })
  await c.read(`/read/computer/${left.number}`, { form: { do: 'leave-out', csrf } })

  clock = o.storage.alarm // 90 days on
  await o.ring()
  assert.deepEqual(rowsOf(o), [])
  assert.deepEqual(computersOf(o).map(r => r.number), [shown.number], 'only the shown row stays')
  assert.equal(o.storage.alarm, null, 'a shown row sets no alarm: it waits for its key')
  assert.deepEqual((await listOf(c)).json.computers.map(r => r.model), ['Swift 3'])

  // The reader deletes a report whose row is on the list: the row stays, said so on the page
  const second = (await c.send(pc('Dell', 'XPS 13'))).json
  const csrf2 = csrfOf(await c.read('/read/computers'))
  await c.read(`/read/computer/${second.number}`, { form: { do: 'show', csrf: csrf2 } })
  assert.equal((await c.read(`/read/report/${second.number}`, { form: { do: 'delete', sure: 'yes', csrf: csrf2 } })).location, '/read/')
  assert.deepEqual((await listOf(c)).json.computers.map(r => r.model).sort(), ['Swift 3', 'XPS 13'])
  assert.match((await c.read('/read/computers')).text, new RegExp(`${second.number}, gone`))
  await c.read(`/read/computer/${second.number}`, { form: { do: 'leave-out', csrf: csrf2 } })
  assert.deepEqual(computersOf(o).map(r => r.number), [shown.number], 'left out once its report is gone: nothing keeps it')

  // A group of checks goes with the reader's Delete: waiting rows with it, shown ones stay
  const a = (await c.send(pc('Framework', 'Laptop 13'))).json
  const b = (await c.send(pc('framework', ' laptop  13'))).json
  await c.read(`/read/computer/${a.number}`, { form: { do: 'show', csrf: csrf2 } })
  const group = rowsOf(o).find(r => r.number === a.number).grp
  assert.equal(rowsOf(o).find(r => r.number === b.number).grp, group, 'one group, however it is written')
  await c.read(`/read/group/${group}`, { form: { do: 'delete', sure: 'yes', csrf: csrf2 } })
  assert.deepEqual(computersOf(o).map(r => r.number).sort(), [shown.number, a.number].sort())

  // The key still removes a shown row whose report is gone; a wrong key gets the same 404
  assert.equal((await c.del(shown.number, `Key ${waiting.key}`)).status, 404)
  assert.equal((await c.del(shown.number, `Key ${shown.key}`)).status, 204)
  assert.equal((await c.del(shown.number, `Key ${shown.key}`)).status, 404, 'and then it is gone')
  assert.equal((await c.del(a.number, `Key ${a.key}`)).status, 204)
  assert.deepEqual(computersOf(o), [])
  assert.equal(countOf(o), 0)
})

test('GET /v1/computers: CORS for https://zirah.org alone, only there; the door counts it', async () => {
  const c = cloud({ ASK_DOOR: makeLimiter(2) })
  const evil = await c.call('/v1/computers', { headers: { Origin: 'https://evil.example' }, address: '203.0.113.5' })
  assert.equal(evil.status, 200)
  assert.equal(evil.headers.get('access-control-allow-origin'), 'https://zirah.org', 'never the origin the visitor names')
  for (const [method, p] of [['OPTIONS', '/v1/computers'], ['POST', '/v1/computers'], ['DELETE', '/v1/computers'], ['GET', '/v1/computers/R-00000']]) {
    const res = await c.call(p, { method, headers: { Origin: 'https://zirah.org' } })
    assert.deepEqual([res.status, res.json], [404, { error: 'not found' }], `${method} ${p}`)
    assert.equal(res.headers.get('access-control-allow-origin'), null, `${method} ${p}`)
  }
  assert.equal((await c.send(check(), { headers: { Origin: 'https://zirah.org' } })).headers.get('access-control-allow-origin'), null, 'sending has none')
  await c.call('/v1/computers', { address: '203.0.113.5' })
  const busy = await c.call('/v1/computers', { address: '203.0.113.5' })
  assert.equal(busy.status, 429)
  assert.equal(busy.headers.get('access-control-allow-origin'), 'https://zirah.org', 'so the page can say so')
  assert.equal(busy.headers.get('cache-control'), 'no-store')
})

// ---------- Costs: what the free plan counts ----------

test('the paths Zirah computers use read single rows by index, never the whole table', async () => {
  const c = cloud()
  const { number, key } = (await c.send(crash())).json
  const o = c.object()
  o.storage.log.length = 0
  await c.send(crash())
  await c.ask([number, 'R-00000'])
  await c.del(number, `Key ${key}`)
  await c.del('R-00000', `Key ${key}`)
  const listed = (await c.send(check())).json // a check with its row, the list, its key
  await c.call('/v1/computers')
  o.nap()
  await c.call('/v1/computers')
  await c.del(listed.number, `Key ${listed.key}`)
  await c.send(check())
  o.nap()
  await c.ask([])
  clock = o.storage.alarm
  await o.ring()
  const plans = new Map()
  for (const { query, bindings } of o.storage.log) {
    if (!/^\s*(SELECT|UPDATE|DELETE)/i.test(query)) continue
    const detail = o.storage.db.prepare(`EXPLAIN QUERY PLAN ${query}`).all(...bindings).map(r => r.detail).join('; ')
    plans.set(query.replace(/\s+/g, ' '), detail)
  }
  assert.ok(plans.size >= 8, `${plans.size} kinds of statement`)
  for (const [query, detail] of plans) assert.doesNotMatch(detail, /\bSCAN (reports|meta|computers)\b/, `${query}\n  → ${detail}`)
})

test('wrangler.toml: only at reports.zirah.org, nothing logged, a SQLite object, two doors, no email in it', () => {
  const toml = fs.readFileSync(path.join(HERE, 'wrangler.toml'), 'utf8')
  const live = toml.split('\n').filter(line => !/^\s*#/.test(line)).join('\n')
  assert.match(live, /^main = "worker\.js"$/m)
  assert.match(live, /^workers_dev = false$/m)
  assert.match(live, /^preview_urls = false$/m)
  assert.match(live, /^routes = \[\n {2}\{ pattern = "reports\.zirah\.org", custom_domain = true \}\n\]$/m)
  assert.ok(live.indexOf('routes = [') < live.indexOf('\n['), 'routes before the first [table], or TOML puts them inside it')
  assert.match(live, /\[observability\]\nenabled = false/)
  assert.doesNotMatch(live, /^\s*(logpush\s*=\s*true|tail_consumers)/m)
  assert.match(live, /\[\[durable_objects\.bindings\]\]\nname = "REPORTS"\nclass_name = "Reports"/)
  assert.match(live, /\[\[migrations\]\]\ntag = "v1"\nnew_sqlite_classes = \["Reports"\]/)
  assert.match(live, /^HOST = "reports\.zirah\.org"$/m)
  assert.match(live, /^ACCESS_TEAM = "/m)
  assert.match(live, /^ACCESS_AUD = "/m)
  assert.match(live, /^JURISDICTION = "(eu|)"$/m)
  assert.match(live, /name = "REPORT_DOOR"\nnamespace_id = "\d+"\nsimple = \{ limit = \d+, period = 60 \}/)
  assert.match(live, /name = "ASK_DOOR"\nnamespace_id = "\d+"\nsimple = \{ limit = \d+, period = 60 \}/)
  const ids = [...live.matchAll(/namespace_id = "(\d+)"/g)].map(m => m[1])
  assert.equal(new Set(ids).size, 2)
  assert.ok(!ids.includes('4201'), 'not the meeting point’s door')
  assert.doesNotMatch(toml, /[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+\.[A-Za-z.]{2,}/, 'no email address in the repo')
  assert.doesNotMatch(live, /^READERS\s*=/m, 'READERS is a secret')
  assert.equal(READ, '/read')
})

// ---------- Privacy: last, so it sees everything the other tests did ----------

test('no address, address code or delete key in what is kept; nothing of a sender in the log; no cookies', async () => {
  const c = cloud()
  const res = await c.send(crash({ text: 'UNIQUE-REPORT-WORDS' }), { address: '192.0.2.77' })
  assert.equal(res.headers.get('set-cookie'), null)
  assert.equal((await c.ask([res.json.number])).headers.get('set-cookie'), null)
  c.object()
  const codes = doors.flatMap(d => d.keys)
  assert.ok(storages.length >= 10)
  for (const storage of storages) {
    const kept = storage.dump()
    for (const address of [...usedAddresses, '192.0.2.77']) assert.ok(!kept.includes(address), `${address} kept`)
    for (const code of codes) assert.ok(!kept.includes(code), 'a door code kept')
    assert.doesNotMatch(kept, /198\.51\.100\.|203\.0\.113\.|192\.0\.2\.|2001:db8/)
    for (const row of storage.db.prepare('SELECT * FROM computers').all()) {
      assert.deepEqual(Object.keys(row), ['number', 'state', 'made', 'maker', 'model', 'cpu', 'gpu', 'wifi', 'zirah', 'arch', 'parts', 'key_hash'])
      assert.ok(!JSON.stringify(row).includes('CHECK-TEXT-WORDS') && !JSON.stringify(row).includes('16 GB'), 'nothing of the report in a row')
    }
  }
  for (const line of printed) {
    assert.doesNotMatch(line, /198\.51\.100\.|203\.0\.113\.|192\.0\.2\.|2001:db8/, 'no address in the log')
    assert.ok(!line.includes('UNIQUE-REPORT-WORDS') && !line.includes('Paint closed') && !line.includes('SHOULD-NOT'), 'no report text in the log')
  }
})

test('Download all, selected, a group or a report: one JSON file, only for the reader, newest first', async () => {
  const c = cloud()
  const a = (await c.send(crash({ text: 'first <b>crash</b>' }))).json.number
  clock += MINUTE
  const b = (await c.send(problem())).json.number
  clock += MINUTE
  const d = (await c.send(crash({ text: 'second crash' }))).json.number
  const groupOfNumber = n => rowsOf(c.object()).find(r => r.number === n).grp

  const list = await c.read('/read/')
  assert.match(list.text, /action="\/read\/download"/)
  assert.match(list.text, /<button class="plain">Download selected<\/button>/)
  assert.match(list.text, /href="\/read\/download\?all=1">Download all</)
  assert.match(list.text, new RegExp(`name="g" value="${groupOfNumber(a)}"`))
  assert.match((await c.read(`/read/group/${groupOfNumber(a)}`)).text, new RegExp(`href="/read/download\\?g=${groupOfNumber(a)}"`))
  assert.match((await c.read(`/read/report/${b}`)).text, new RegExp(`href="/read/download\\?r=${b}"`))

  const all = await c.read('/read/download?all=1')
  assert.equal(all.status, 200)
  assert.equal(all.headers.get('content-type'), 'application/json; charset=utf-8')
  assert.match(all.headers.get('content-disposition'), /^attachment; filename="zirah-reports-\d{4}-\d\d-\d\d-\d{4}\.json"$/)
  for (const [name, value] of Object.entries(SECURITY_HEADERS)) assert.equal(all.headers.get(name), value)
  assert.deepEqual(all.json.reports.map(r => r.number), [d, b, a], 'newest first')
  assert.deepEqual([all.json.count, all.json.leftOut, all.json.picked], [3, 0, 'all'])
  const first = all.json.reports[2]
  assert.deepEqual([first.text, first.state, first.group, first.app.id], ['first <b>crash</b>', 'sent', groupOfNumber(a), 'org.zirah.Paint'])
  assert.ok(all.json.reports.every(r => !('keyHash' in r) && !('key_hash' in r)), 'no delete-key hash')

  const crashes = await c.read(`/read/download?g=${groupOfNumber(a)}`)
  assert.deepEqual(crashes.json.reports.map(r => r.number).sort(), [a, d].sort())
  const picked = await c.read(`/read/download?g=${groupOfNumber(b)}&r=${a}`)
  assert.deepEqual(picked.json.reports.map(r => r.number), [b, a])
  assert.deepEqual((await c.read(`/read/download?r=${d}`)).json.reports.map(r => r.number), [d])

  assert.equal((await c.read('/read/download')).status, 400, 'nothing ticked')
  assert.match((await c.read('/read/download')).text, /Tick the groups you want first/)
  assert.equal((await c.read('/read/download?g=nope')).status, 400)
  assert.equal((await c.read('/read/download?g=0123456789abcdef')).status, 404, 'a group that is gone')
  assert.equal((await c.read('/read/download?all=1', { method: 'POST' })).status, 404, 'only GET')
  assert.equal(countOf(c.object()), 3, 'downloading changes nothing')
  assert.ok(rowsOf(c.object()).every(r => r.state === 'sent'))
  assert.equal((await c.read('/read/download?all=1', { token: '' })).status, 403)
  assert.equal((await c.read('/read/download?all=1', { token: await team.token({ email: 'someone@example.org' }) })).status, 403)
})
