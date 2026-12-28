// Tests for the Zirah report receiver. Run: node --test src/problems/receiver/
// Each test starts a receiver on a random port with its own temp data folder and
// a clock the test can move, so hours, days and code steps pass instantly.

import { test, after } from 'node:test'
import assert from 'node:assert/strict'
import fs from 'node:fs'
import path from 'node:path'
import crypto from 'node:crypto'
import http from 'node:http'
import {
  startReceiver, loadConfig, hashPassword, verifyPassword, totp, base32Encode, base32Decode, otpauthUri, checkReport,
} from './receiver.mjs'

const PASSWORD = 'a long test password for the reader'
const PASSWORD_HASH = hashPassword(PASSWORD)
const TOTP_SECRET = base32Encode(crypto.randomBytes(20))
const TEMP = process.env.TMPDIR || '/tmp'
const MINUTE = 60_000, HOUR = 60 * MINUTE, DAY = 24 * HOUR
let clock = Date.parse('2026-12-21T12:00:30Z')

// Everything the receiver prints, to check later that no address or report text was logged.
const printed = []
for (const name of ['log', 'info', 'warn', 'error']) {
  const original = console[name]
  console[name] = (...args) => { printed.push(args.join(' ')); original(...args) }
}

const running = []
const dataDirs = []
const usedAddresses = new Set()
after(async () => {
  await Promise.all(running.map(r => r.close()))
  for (const dir of dataDirs) fs.rmSync(dir, { recursive: true, force: true })
})

function tempDir() {
  const dir = fs.mkdtempSync(path.join(TEMP, 'zirah-receiver-'))
  dataDirs.push(dir)
  return dir
}

async function start(extra = {}) {
  const dataDir = extra.dataDir ?? tempDir()
  const r = await startReceiver({
    port: 0, host: '127.0.0.1', dataDir, readerPasswordHash: PASSWORD_HASH, totpSecret: TOTP_SECRET,
    publicUrl: 'http://localhost:8080', trustProxy: true, now: () => clock, ...extra,
  })
  running.push(r)
  return { ...r, dataDir, base: `http://127.0.0.1:${r.port}`, reports: path.join(dataDir, 'reports') }
}

const crash = (over = {}) => ({
  format: 1, kind: 'crash', sentBy: 'person',
  app: { id: 'org.zirah.Paint', name: 'Paint', version: '0.9.6' },
  signal: 'SIGSEGV', frames: ['QImage::transformed', 'Paint::rotate', 'Canvas::apply', 'main'],
  zirah: '0.9.6', arch: 'arm64', text: 'Paint closed while turning a picture.', ...over,
})
const problem = (over = {}) => ({
  format: 1, kind: 'problem', sentBy: 'person', app: { id: 'org.zirah.Files', name: 'Files', version: '0.9.6' },
  problemKind: 'too-slow', zirah: '0.9.6', arch: 'x86-64', text: 'Opening a big folder takes a minute.', ...over,
})

// Each call comes from a new made-up address unless one is given, so the flood limit
// only bites where a test means it to.
let nextAddress = 1
async function post(base, pathname, body, { address, headers = {} } = {}) {
  address ??= `198.51.100.${nextAddress++ % 250}`
  usedAddresses.add(address)
  const res = await fetch(base + pathname, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', 'X-Forwarded-For': `${address}, 10.0.0.1`, ...headers },
    body: typeof body === 'string' ? body : JSON.stringify(body),
  })
  const text = await res.text()
  let json = null
  try { json = JSON.parse(text) } catch { /* not JSON */ }
  return { status: res.status, json, headers: res.headers }
}
const sendReport = (base, body, opts) => post(base, '/v1/reports', body, opts)
const statusOf = async (base, numbers) => (await post(base, '/v1/status', { numbers })).json.statuses
const readFile = (r, number) => JSON.parse(fs.readFileSync(path.join(r.reports, `${number}.json`), 'utf8'))

// A tiny browser for the reading page: keeps the cookie, does not follow redirects.
// With an address, it comes through the proxy from there.
function browser(base, address) {
  let cookie = ''
  async function go(pathname, form) {
    const res = await fetch(base + pathname, {
      method: form ? 'POST' : 'GET',
      redirect: 'manual',
      headers: { ...(cookie && { Cookie: cookie }), ...(form && { 'Content-Type': 'application/x-www-form-urlencoded' }),
                 ...(address && { 'X-Forwarded-For': `${address}, 10.0.0.1` }) },
      body: form ? new URLSearchParams(form).toString() : undefined,
    })
    const setCookie = res.headers.get('set-cookie')
    if (setCookie) cookie = setCookie.split(';')[0].endsWith('=') ? '' : setCookie.split(';')[0]
    return { status: res.status, text: await res.text(), headers: res.headers, location: res.headers.get('location'), setCookie }
  }
  return { go, get cookie() { return cookie }, set cookie(v) { cookie = v } }
}
const csrfOf = page => /name="csrf" value="([^"]+)"/.exec(page.text)?.[1]

async function signIn(b) {
  let page = await b.go('/')
  page = await b.go('/sign-in', { csrf: csrfOf(page), password: PASSWORD })
  assert.equal(page.status, 303)
  page = await b.go('/')
  clock += 30_000 // a code works only once, so every sign-in gets a fresh 30-second step
  page = await b.go('/sign-in/code', { csrf: csrfOf(page), code: totp(TOTP_SECRET, clock) })
  assert.equal(page.status, 303)
  return b.go('/')
}

// ---------- 1. POST /v1/reports ----------

test('a good crash report is stored as its own file with a number, a delete key and a group', async () => {
  const r = await start()
  const res = await sendReport(r.base, crash())
  assert.equal(res.status, 201)
  assert.match(res.json.number, /^R-[0-9A-HJKMNP-TV-Z]{5}$/)
  assert.match(res.json.key, /^[A-Za-z0-9_-]{43}$/)
  assert.deepEqual(Object.keys(res.json).sort(), ['key', 'number'])

  const saved = readFile(r, res.json.number)
  assert.equal(saved.number, res.json.number)
  assert.equal(saved.received, '2026-12-21T12:00Z') // to the minute
  assert.equal(saved.keyHash, crypto.createHash('sha256').update(res.json.key).digest('hex'))
  assert.ok(!JSON.stringify(saved).includes(res.json.key), 'the key itself is never stored')
  assert.equal(saved.state, 'sent')
  assert.equal(saved.fixedIn, null)
  assert.match(saved.group, /^[0-9a-f]{16}$/)
  for (const [field, value] of Object.entries(crash())) assert.deepEqual(saved[field], value)
  assert.deepEqual(fs.readdirSync(r.reports), [`${res.json.number}.json`], 'no temp files left behind')
})

test('sentBy "itself" needs consent; problems need a problem kind', async () => {
  const r = await start()
  assert.equal((await sendReport(r.base, crash({ sentBy: 'itself' }))).status, 400)
  const ok = await sendReport(r.base, crash({ sentBy: 'itself', consent: { since: '2026-12-01T09:30:00+05:00', words: 42 } }))
  assert.equal(ok.status, 201)
  assert.deepEqual(readFile(r, ok.json.number).consent, { since: '2026-12-01T09:30:00+05:00', words: 42 })
  assert.equal((await sendReport(r.base, problem())).status, 201)
  assert.equal((await sendReport(r.base, problem({ problemKind: undefined }))).status, 400)
})

test('anything outside the rules gets 400 with an error, and nothing is stored', async () => {
  const r = await start()
  const long = n => 'x'.repeat(n)
  const bad = {
    'not an object': [1, 2],
    'unknown field': crash({ extra: true }),
    'unknown field in app': crash({ app: { id: 'org.zirah.Paint', name: 'Paint', version: '1', icon: 'x' } }),
    'unknown field in consent': crash({ sentBy: 'itself', consent: { since: '2026-12-01T09:30:00Z', words: 3, who: 'me' } }),
    'format 2': crash({ format: 2 }),
    'format as text': crash({ format: '1' }),
    'unknown kind': crash({ kind: 'bug' }),
    'unknown sentBy': crash({ sentBy: 'robot' }),
    'consent words 0': crash({ sentBy: 'itself', consent: { since: '2026-12-01T09:30:00Z', words: 0 } }),
    'consent words not whole': crash({ sentBy: 'itself', consent: { since: '2026-12-01T09:30:00Z', words: 1.5 } }),
    'consent since not a date': crash({ sentBy: 'itself', consent: { since: 'yesterday', words: 3 } }),
    'app missing': crash({ app: undefined }),
    'app id with spaces': crash({ app: { id: 'org zirah', name: 'Paint', version: '1' } }),
    'app name too long': crash({ app: { id: 'org.zirah.Paint', name: long(101), version: '1' } }),
    'app name with a new line': crash({ app: { id: 'org.zirah.Paint', name: 'Pa\nint', version: '1' } }),
    'problemKind on a crash': crash({ problemKind: 'idea' }),
    'unknown problemKind': problem({ problemKind: 'ugly' }),
    'signal on a problem': problem({ signal: 'SIGSEGV' }),
    'unknown signal': crash({ signal: 'SIGHUP' }),
    'too many frames': crash({ frames: Array(33).fill('f') }),
    'frame too long': crash({ frames: [long(201)] }),
    'frame not a string': crash({ frames: [3] }),
    'zirah not a version': crash({ zirah: '<b>' }),
    'unknown arch': crash({ arch: 'riscv64' }),
    'text missing': crash({ text: undefined }),
    'text empty': crash({ text: '' }),
    'text too long': crash({ text: long(60_001) }),
    'text with a broken character': crash({ text: 'a\ud800b' }),
  }
  for (const [why, body] of Object.entries(bad)) {
    const res = await sendReport(r.base, body)
    assert.equal(res.status, 400, why)
    assert.equal(typeof res.json.error, 'string', why)
  }
  const notJson = await sendReport(r.base, '{"format":1,')
  assert.equal(notJson.status, 400)
  const wrongType = await sendReport(r.base, JSON.stringify(crash()), { headers: { 'Content-Type': 'text/plain' } })
  assert.equal(wrongType.status, 415)
  assert.deepEqual(fs.readdirSync(r.reports), [])

  // The edges that are allowed.
  assert.equal(checkReport(crash({ text: long(60_000), frames: Array(32).fill(long(200)) })), null)
  assert.equal(checkReport(crash({ signal: undefined, frames: undefined })), null)
  assert.equal(checkReport(crash({ signal: 'signal 3' })), null)
  assert.equal(checkReport(crash({ app: { id: 'zirah-paint', name: 'zirah-paint', version: '' } })), null)
})

// Sends the headers and only part of the body, then waits for the answer.
function partialPost(port, headers, firstPart) {
  return new Promise((resolve, reject) => {
    const req = http.request({ host: '127.0.0.1', port, method: 'POST', path: '/v1/reports', headers }, res => {
      let body = ''
      res.on('data', c => { body += c })
      res.on('end', () => { resolve({ status: res.statusCode, body, connection: res.headers.connection }); req.destroy() })
    })
    req.on('error', reject)
    req.write(firstPart) // and never the rest
  })
}

test('a body over 64 KB gets 413 before the rest is sent', async () => {
  const r = await start()
  const announced = await partialPost(r.port, { 'Content-Type': 'application/json', 'Content-Length': 100_000 }, 'x'.repeat(1000))
  assert.equal(announced.status, 413)
  assert.equal(announced.connection, 'close')
  // No Content-Length (chunked): the receiver stops as soon as it has seen more than 64 KB.
  const streamed = await partialPost(r.port, { 'Content-Type': 'application/json' }, 'x'.repeat(70 * 1024))
  assert.equal(streamed.status, 413)
  assert.equal(JSON.parse(streamed.body).error, 'the body is too large')
  const justFits = JSON.stringify(crash({ text: 'y'.repeat(60_000) }))
  assert.ok(Buffer.byteLength(justFits) <= 64 * 1024)
  assert.equal((await sendReport(r.base, justFits)).status, 201)
})

test('reports are grouped by app + signal + first 3 frames, or app + problem kind', async () => {
  const r = await start()
  const groupOf = async body => readFile(r, (await sendReport(r.base, body)).json.number).group
  const a = await groupOf(crash())
  assert.equal(await groupOf(crash({ frames: ['QImage::transformed', 'Paint::rotate', 'Canvas::apply', 'other'] })), a)
  assert.equal(await groupOf(crash({ app: { id: 'org.zirah.Paint', name: 'Paint', version: '0.9.7' }, text: 'other words' })), a)
  assert.notEqual(await groupOf(crash({ frames: ['QImage::transformed', 'Paint::flip', 'Canvas::apply'] })), a)
  assert.notEqual(await groupOf(crash({ signal: 'SIGABRT' })), a)
  assert.notEqual(await groupOf(crash({ app: { id: 'org.zirah.Draw', name: 'Draw', version: '1' } })), a)
  const p = await groupOf(problem())
  assert.equal(await groupOf(problem({ text: 'Also slow with pictures.' })), p)
  assert.notEqual(await groupOf(problem({ problemKind: 'looks-wrong' })), p)
})

// ---------- 2. Flood limit ----------

test('at most 20 reports per address per hour; a new salt drops all counts', async () => {
  const r = await start()
  for (let i = 0; i < 20; i++) assert.equal((await sendReport(r.base, crash(), { address: '203.0.113.50' })).status, 201)
  const blocked = await sendReport(r.base, crash(), { address: '203.0.113.50' })
  assert.equal(blocked.status, 429)
  assert.equal((await sendReport(r.base, crash(), { address: '203.0.113.51' })).status, 201, 'other addresses are not blocked')
  clock += HOUR
  assert.equal((await sendReport(r.base, crash(), { address: '203.0.113.50' })).status, 201, 'counts are gone after the hour')
})

test('without trustProxy, X-Forwarded-For is ignored', async () => {
  const r = await start({ trustProxy: false })
  for (let i = 0; i < 20; i++) assert.equal((await sendReport(r.base, crash())).status, 201) // all from 127.0.0.1
  assert.equal((await sendReport(r.base, crash(), { address: '192.0.2.99' })).status, 429)
})

// ---------- 3. Status ----------

test('status gives only the state, and "gone" for unknown or deleted numbers', async () => {
  const r = await start()
  const one = (await sendReport(r.base, crash())).json
  const two = (await sendReport(r.base, crash())).json
  await fetch(`${r.base}/v1/reports/${two.number}`, { method: 'DELETE', headers: { Authorization: `Key ${two.key}` } })
  const statuses = await statusOf(r.base, [one.number, two.number, 'R-00000'])
  assert.deepEqual(statuses, {
    [one.number]: { state: 'sent', fixedIn: null },
    [two.number]: { state: 'gone' },
    'R-00000': { state: 'gone' },
  })
  assert.equal((await post(r.base, '/v1/status', { numbers: Array(51).fill(one.number) })).status, 400)
  assert.equal((await post(r.base, '/v1/status', { numbers: ['R-ILOU0'] })).status, 400)
  assert.equal((await post(r.base, '/v1/status', { numbers: [], more: 1 })).status, 400)
  assert.deepEqual((await post(r.base, '/v1/status', { numbers: [] })).json, { statuses: {} })
})

test('at most 120 status questions per address per hour', async () => {
  const r = await start()
  for (let i = 0; i < 120; i++) assert.equal((await post(r.base, '/v1/status', { numbers: [] }, { address: '203.0.113.60' })).status, 200)
  const blocked = await post(r.base, '/v1/status', { numbers: [] }, { address: '203.0.113.60' })
  assert.equal(blocked.status, 429)
  assert.equal(blocked.headers.get('retry-after'), '3600')
  assert.equal((await post(r.base, '/v1/status', { numbers: [] }, { address: '203.0.113.61' })).status, 200)
  clock += HOUR
  assert.equal((await post(r.base, '/v1/status', { numbers: [] }, { address: '203.0.113.60' })).status, 200)
})

// ---------- 4. Delete with the key ----------

test('delete needs the right key; a wrong key and an unknown number get the same 404', async () => {
  const r = await start()
  const { number, key } = (await sendReport(r.base, crash())).json
  const del = async (n, auth) => {
    const res = await fetch(`${r.base}/v1/reports/${n}`, { method: 'DELETE', headers: auth ? { Authorization: auth } : {} })
    return { status: res.status, body: await res.text() }
  }
  const wrongKey = await del(number, `Key ${crypto.randomBytes(32).toString('base64url')}`)
  const unknown = await del('R-00000', `Key ${key}`)
  assert.equal(wrongKey.status, 404)
  assert.deepEqual(unknown, wrongKey)
  assert.deepEqual(await del(number), wrongKey)
  assert.deepEqual(await del(number, `Bearer ${key}`), wrongKey)
  assert.ok(fs.existsSync(path.join(r.reports, `${number}.json`)))

  assert.deepEqual(await del(number, `Key ${key}`), { status: 204, body: '' })
  assert.ok(!fs.existsSync(path.join(r.reports, `${number}.json`)))
  assert.deepEqual(await del(number, `Key ${key}`), wrongKey)
  assert.deepEqual(await statusOf(r.base, [number]), { [number]: { state: 'gone' } })
})

// ---------- 5. Purge after 90 days ----------

test('reports older than 90 days are deleted on start and every hour', async () => {
  const r = await start()
  const old = (await sendReport(r.base, crash())).json.number
  clock += 2 * DAY
  const newer = (await sendReport(r.base, crash())).json.number
  clock += 89 * DAY
  r.purge() // what the hourly timer runs
  assert.deepEqual(await statusOf(r.base, [old, newer]), { [old]: { state: 'gone' }, [newer]: { state: 'sent', fixedIn: null } })
  assert.ok(!fs.existsSync(path.join(r.reports, `${old}.json`)))
  assert.ok(printed.some(line => line.includes('removed 1 report(s) older than 90 days')))

  // On start: a folder with a report from 100 days ago and a half-written temp file.
  const dataDir = tempDir()
  const reports = path.join(dataDir, 'reports')
  fs.mkdirSync(reports)
  const stale = { ...readFile(r, newer), number: 'R-0AAAA', received: new Date(clock - 100 * DAY).toISOString().slice(0, 16) + 'Z' }
  const fresh = { ...stale, number: 'R-0BBBB', received: new Date(clock - DAY).toISOString().slice(0, 16) + 'Z' }
  fs.writeFileSync(path.join(reports, 'R-0AAAA.json'), JSON.stringify(stale))
  fs.writeFileSync(path.join(reports, 'R-0BBBB.json'), JSON.stringify(fresh))
  fs.writeFileSync(path.join(reports, 'R-0CCCC.json.1234.tmp'), '{"half')
  const again = await start({ dataDir })
  assert.deepEqual(fs.readdirSync(reports), ['R-0BBBB.json'])
  assert.deepEqual(await statusOf(again.base, ['R-0AAAA', 'R-0BBBB']), {
    'R-0AAAA': { state: 'gone' }, 'R-0BBBB': { state: 'sent', fixedIn: null },
  })
})

// ---------- Reading page ----------

test('codes follow RFC 6238 (SHA-1, 30 s, 6 digits)', () => {
  const secret = base32Encode(Buffer.from('12345678901234567890'))
  assert.equal(secret, 'GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ')
  assert.equal(totp(secret, 59_000), '287082')
  assert.equal(totp(secret, 1_111_111_109_000), '081804')
  assert.equal(totp(secret, 1_234_567_890_000), '005924')
  assert.equal(totp(secret, 20_000_000_000_000), '353130')
  assert.deepEqual(base32Decode(secret), Buffer.from('12345678901234567890'))
})

test('sign-in takes the password, then a 6-digit code, then gives a 12-hour session cookie', async () => {
  const r = await start()
  const b = browser(r.base)
  let page = await b.go('/')
  assert.equal(page.status, 200)
  assert.match(page.text, /name="password"/)
  assert.equal(page.headers.get('content-security-policy'),
    "default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'")
  assert.equal(page.headers.get('x-content-type-options'), 'nosniff')
  assert.equal(page.headers.get('referrer-policy'), 'no-referrer')
  assert.equal(page.headers.get('cache-control'), 'no-store')
  assert.doesNotMatch(page.text, /<script/i)
  const visitor = b.cookie

  assert.equal((await b.go('/sign-in', { password: PASSWORD })).status, 403, 'no CSRF token')
  assert.equal((await b.go('/sign-in', { csrf: 'made-up', password: PASSWORD })).status, 403)
  const wrong = await b.go('/sign-in', { csrf: csrfOf(page), password: 'not it' })
  assert.equal(wrong.status, 401)
  assert.match(wrong.text, /not right/)

  page = await b.go('/sign-in', { csrf: csrfOf(page), password: PASSWORD })
  assert.equal(page.status, 303)
  assert.notEqual(b.cookie, visitor)
  page = await b.go('/')
  assert.match(page.text, /name="code"/)
  assert.equal((await b.go('/sign-in/code', { csrf: csrfOf(page), code: '000000' === totp(TOTP_SECRET, clock) ? '111111' : '000000' })).status, 401)
  assert.equal((await b.go('/sign-in/code', { csrf: csrfOf(page), code: 'abc' })).status, 401)
  // One step early is still fine (clocks drift).
  page = await b.go('/sign-in/code', { csrf: csrfOf(page), code: totp(TOTP_SECRET, clock - 30_000) })
  assert.equal(page.status, 303)
  assert.match(page.setCookie, /^session=[A-Za-z0-9_-]{43}; HttpOnly; SameSite=Strict; Path=\/; Max-Age=43200$/)
  page = await b.go('/')
  assert.match(page.text, /Sign out/)
  assert.match(page.text, /No reports yet/)
})

test('the cookie is Secure (and __Host-) unless publicUrl is http://', async () => {
  const r = await start({ publicUrl: 'https://reports.zirah.org' })
  const page = await browser(r.base).go('/')
  assert.match(page.setCookie, /^__Host-session=[A-Za-z0-9_-]{43}; HttpOnly; Secure; SameSite=Strict; Path=\/$/)
})

test('a used code does not work a second time', async () => {
  const r = await start()
  const first = browser(r.base)
  await signIn(first)
  const second = browser(r.base)
  let page = await second.go('/')
  page = await second.go('/sign-in', { csrf: csrfOf(page), password: PASSWORD })
  page = await second.go('/')
  assert.equal((await second.go('/sign-in/code', { csrf: csrfOf(page), code: totp(TOTP_SECRET, clock) })).status, 401)
})

test('after 10 failed sign-ins in 15 minutes from one address, that address waits; after 50 from anywhere, everyone does', async () => {
  const r = await start()
  const b = browser(r.base, '203.0.113.7')
  const page = await b.go('/')
  const csrf = csrfOf(page)
  for (let i = 0; i < 10; i++) assert.equal((await b.go('/sign-in', { csrf, password: `wrong ${i}` })).status, 401)
  const blocked = await b.go('/sign-in', { csrf, password: PASSWORD })
  assert.equal(blocked.status, 429)
  assert.match(blocked.text, /Wait 15 minutes/)
  // The owner, somewhere else, isn't locked out by a stranger
  const owner = browser(r.base, '198.51.100.200')
  assert.equal((await owner.go('/sign-in', { csrf: csrfOf(await owner.go('/')), password: PASSWORD })).status, 303)
  // Many addresses at once: 40 more failures make 50, and then everyone waits
  for (let i = 0; i < 40; i++) {
    const v = browser(r.base, `192.0.2.${i + 1}`)
    assert.equal((await v.go('/sign-in', { csrf: csrfOf(await v.go('/')), password: 'wrong' })).status, 401)
  }
  const late = browser(r.base, '198.51.100.201')
  assert.equal((await late.go('/sign-in', { csrf: csrfOf(await late.go('/')), password: PASSWORD })).status, 429)
  clock += 15 * MINUTE + 1000
  assert.equal((await b.go('/sign-in', { csrf, password: PASSWORD })).status, 303)
})

test('sessions end after 12 hours and on sign-out', async () => {
  const r = await start()
  const b = browser(r.base)
  assert.match((await signIn(b)).text, /Sign out/)
  clock += 12 * HOUR + 1000
  assert.match((await b.go('/')).text, /name="password"/)

  const page = await signIn(b)
  const kept = b.cookie
  assert.equal((await b.go('/sign-out', { csrf: csrfOf(page) })).status, 303)
  assert.equal(b.cookie, '')
  b.cookie = kept // the old cookie, sent again
  assert.match((await b.go('/')).text, /name="password"/)
  assert.equal((await b.go('/group/0123456789abcdef')).status, 303)
})

test('groups list, filters, group page and report page; every field is escaped', async () => {
  const r = await start()
  const nasty = crash({
    app: { id: 'org.zirah.Paint', name: '<b>Paint</b>', version: '0.9.6' },
    frames: ['<img src=x onerror=alert(1)>', 'b', 'c'],
    text: '<script>alert("hi")</script>\nSecond line & more',
  })
  const { number } = (await sendReport(r.base, nasty)).json
  await sendReport(r.base, problem())
  const b = browser(r.base)
  const list = await signIn(b)
  assert.match(list.text, /2 reports in 2 groups/)
  assert.match(list.text, /&lt;b&gt;Paint&lt;\/b&gt;/)
  assert.match(list.text, /Too slow/)
  assert.match(list.text, /SIGSEGV/)
  for (const page of [list]) assert.doesNotMatch(page.text, /<b>Paint|<script>|<img/)

  const onlyFiles = await b.go('/?app=org.zirah.Files')
  assert.match(onlyFiles.text, /Too slow/)
  assert.doesNotMatch(onlyFiles.text, /SIGSEGV<\/td>/)
  assert.match((await b.go('/?state=fixed')).text, /No groups match/)
  assert.match((await b.go('/?state=sent')).text, /SIGSEGV/)

  const group = readFile(r, number).group
  const groupPage = await b.go(`/group/${group}`)
  assert.equal(groupPage.status, 200)
  assert.match(groupPage.text, new RegExp(`/report/${number}`))
  assert.match(groupPage.text, /&lt;img src=x onerror=alert\(1\)&gt;/)
  assert.doesNotMatch(groupPage.text, /<b>Paint|<script>|<img/)

  const reportPage = await b.go(`/report/${number}`)
  assert.equal(reportPage.status, 200)
  assert.match(reportPage.text, /<pre>&lt;script&gt;alert\(&quot;hi&quot;\)&lt;\/script&gt;\nSecond line &amp; more<\/pre>/)
  assert.doesNotMatch(reportPage.text, /<b>Paint|<script>|<img/)
  assert.equal((await b.go('/report/R-00000')).status, 404)
  assert.equal((await browser(r.base).go(`/report/${number}`)).status, 303, 'not signed in: back to sign-in')
})

test('Mark read, Mark fixed in, Delete — for one report and a whole group, with CSRF checked', async () => {
  const r = await start()
  const a = (await sendReport(r.base, crash())).json.number
  const c = (await sendReport(r.base, crash({ text: 'again' }))).json.number
  const solo = (await sendReport(r.base, problem())).json.number
  const group = readFile(r, a).group
  const b = browser(r.base)
  const csrf = csrfOf(await signIn(b))
  const states = () => statusOf(r.base, [a, c, solo])

  assert.equal((await b.go(`/report/${a}`, { do: 'read' })).status, 403, 'no token')
  assert.equal((await b.go(`/report/${a}`, { do: 'read', csrf: 'x'.repeat(43) })).status, 403)
  const stranger = browser(r.base) // a visitor's own token is not enough
  const strangerCsrf = csrfOf(await stranger.go('/'))
  assert.equal((await stranger.go(`/report/${a}`, { do: 'delete', sure: 'yes', csrf: strangerCsrf })).status, 303)
  assert.equal((await states())[a].state, 'sent')

  assert.equal((await b.go(`/report/${a}`, { do: 'read', csrf })).location, `/report/${a}`)
  assert.deepEqual((await states())[a], { state: 'read', fixedIn: null })
  assert.equal((await b.go(`/group/${group}`, { do: 'fixed', version: '<0.9.7>', csrf })).status, 400)
  assert.equal((await b.go(`/group/${group}`, { do: 'fixed', version: '0.9.7', csrf })).location, `/group/${group}`)
  assert.deepEqual(await states(), {
    [a]: { state: 'fixed', fixedIn: '0.9.7' }, [c]: { state: 'fixed', fixedIn: '0.9.7' }, [solo]: { state: 'sent', fixedIn: null },
  })
  await b.go(`/group/${group}`, { do: 'read', csrf })
  assert.equal((await states())[a].state, 'fixed', 'marking a group read leaves fixed reports alone')

  assert.equal((await b.go(`/report/${solo}`, { do: 'delete', csrf })).status, 400, 'needs the "Yes, delete" tick')
  assert.equal((await b.go(`/report/${solo}`, { do: 'delete', sure: 'yes', csrf })).location, '/')
  assert.equal((await b.go(`/group/${group}`, { do: 'delete', sure: 'yes', csrf })).location, '/')
  assert.deepEqual(await states(), { [a]: { state: 'gone' }, [c]: { state: 'gone' }, [solo]: { state: 'gone' } })
  assert.deepEqual(fs.readdirSync(r.reports), [])
})

// ---------- Settings and setup pieces ----------

test('config.json is read and environment variables override it', () => {
  const dir = tempDir()
  const file = path.join(dir, 'config.json')
  fs.writeFileSync(file, JSON.stringify({ port: 9000, dataDir: './stuff', publicUrl: 'https://a.example', trustProxy: true, totpSecret: 'AAAA' }))
  const cfg = loadConfig(file, { PORT: '7000', REPORTS_TRUST_PROXY: 'false', REPORTS_TOTP_SECRET: 'BBBB' })
  assert.equal(cfg.port, 7000)
  assert.equal(cfg.trustProxy, false)
  assert.equal(cfg.totpSecret, 'BBBB')
  assert.equal(cfg.publicUrl, 'https://a.example')
  assert.equal(cfg.dataDir, path.join(dir, 'stuff'))
  const none = loadConfig(path.join(dir, 'missing.json'), {})
  assert.equal(none.port, 8080)
  assert.equal(none.dataDir, path.join(dir, 'data'))
})

test('passwords are kept as scrypt hashes; the otpauth URI is right for authenticator apps', async () => {
  assert.match(PASSWORD_HASH, /^scrypt\$32768\$8\$1\$[A-Za-z0-9+/=]+\$[A-Za-z0-9+/=]+$/)
  assert.equal(await verifyPassword(PASSWORD, PASSWORD_HASH), true)
  assert.equal(await verifyPassword('nope', PASSWORD_HASH), false)
  const uri = new URL(otpauthUri(TOTP_SECRET, 'https://reports.zirah.org'))
  assert.equal(uri.protocol, 'otpauth:')
  assert.equal(uri.host, 'totp')
  assert.equal(decodeURIComponent(uri.pathname), '/Zirah reports:reports.zirah.org')
  assert.equal(uri.searchParams.get('secret'), TOTP_SECRET)
  assert.equal(uri.searchParams.get('issuer'), 'Zirah reports')
  assert.equal(uri.searchParams.get('digits'), '6')
  assert.equal(uri.searchParams.get('period'), '30')
  assert.equal(uri.searchParams.get('algorithm'), 'SHA1')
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
async function get(base, pathname, { method = 'GET', headers = {} } = {}) {
  const address = `198.51.100.${nextAddress++ % 250}`
  usedAddresses.add(address)
  const res = await fetch(base + pathname, { method, headers: { 'X-Forwarded-For': `${address}, 10.0.0.1`, ...headers } })
  const text = await res.text()
  let json = null
  try { json = JSON.parse(text) } catch { /* not JSON */ }
  return { status: res.status, json, headers: res.headers }
}
const listOf = base => get(base, '/v1/computers', { headers: { Origin: 'https://zirah.org' } })
const rowsIn = r => fs.readdirSync(path.join(r.dataDir, 'computers')).sort()
const del = (base, number, key) => fetch(`${base}/v1/reports/${number}`, { method: 'DELETE', headers: { Authorization: `Key ${key}`, 'X-Forwarded-For': '198.51.100.249, 10.0.0.1' } })

test('a check with the second tick keeps a waiting row apart; the list shows it only after Show; its key removes both', async () => {
  const r = await start()
  const sent = await sendReport(r.base, check())
  assert.equal(sent.status, 201)
  const { number, key } = sent.json
  assert.deepEqual(readFile(r, number).check, check().check, 'the check is kept with its report')
  const file = path.join(r.dataDir, 'computers', `${number}.json`)
  const row = JSON.parse(fs.readFileSync(file, 'utf8'))
  assert.deepEqual(row, {
    number, state: 'waiting', made: new Date(clock).toISOString().slice(0, 7), maker: 'Acer', model: 'Predator PH16-71',
    cpu: 'Intel Core i7-13700HX', gpu: ['NVIDIA GeForce RTX 4060 Laptop'], wifi: 'Intel Wi-Fi 6 AX200', zirah: '0.9.12', arch: 'x86-64',
    parts: check().check.parts, keyHash: readFile(r, number).keyHash,
  }, 'nothing but the row: no text, memory, chassis or steps')
  const quiet = await sendReport(r.base, check({}, { list: false }))
  assert.deepEqual(rowsIn(r), [`${number}.json`], 'no row without the second tick')

  let list = await listOf(r.base)
  assert.deepEqual([list.status, list.json], [200, { format: 1, computers: [] }], 'a waiting row is not public')
  assert.equal(list.headers.get('access-control-allow-origin'), 'https://zirah.org')
  assert.equal(list.headers.get('cache-control'), 'public, max-age=300')
  assert.equal(list.headers.get('content-type'), 'application/json; charset=utf-8')
  assert.equal(list.headers.get('set-cookie'), null)

  const anon = browser(r.base)
  assert.deepEqual([(await anon.go('/computers')).status, (await anon.go('/computers')).location], [303, '/'])
  const b = browser(r.base)
  assert.match((await signIn(b)).text, /<b>Computers for the list<\/b><\/a>: 1 waiting to be looked at · 0 on the list · 0 left out/)
  const page = await b.go('/computers')
  assert.equal(page.status, 200)
  assert.match(page.text, /<b>Acer Predator PH16-71<\/b>/)
  assert.match(page.text, new RegExp(`<a href="/report/${number}">${number}</a>`))
  const csrf = csrfOf(page)
  assert.equal((await b.go(`/computer/${number}`, { do: 'show' })).status, 403, 'no token')
  assert.equal((await anon.go(`/computer/${number}`, { do: 'show', csrf: csrfOf(await anon.go('/')) })).location, '/', 'not signed in')
  assert.equal((await b.go(`/computer/${number}`, { do: 'publish', csrf })).status, 400)
  assert.equal((await b.go('/computer/R-00000', { do: 'show', csrf })).status, 404)
  assert.equal((await b.go(`/computer/${quiet.json.number}`, { do: 'show', csrf })).status, 404, 'a check without the tick has no row to show')
  assert.equal((await listOf(r.base)).json.computers.length, 0)

  assert.equal((await b.go(`/computer/${number}`, { do: 'show', csrf })).location, '/computers')
  list = await listOf(r.base)
  assert.deepEqual(list.json.computers, [{
    made: row.made, maker: 'Acer', model: 'Predator PH16-71', cpu: 'Intel Core i7-13700HX', gpu: ['NVIDIA GeForce RTX 4060 Laptop'],
    wifi: 'Intel Wi-Fi 6 AX200', zirah: '0.9.12', arch: 'x86-64', parts: check().check.parts,
  }])
  await b.go(`/computer/${number}`, { do: 'leave-out', csrf })
  assert.deepEqual((await listOf(r.base)).json.computers, [], 'left out: off the list')
  assert.equal(JSON.parse(fs.readFileSync(file, 'utf8')).state, 'left-out')
  await b.go(`/computer/${number}`, { do: 'show', csrf })

  assert.equal((await del(r.base, number, 'x'.repeat(43))).status, 404)
  assert.equal((await listOf(r.base)).json.computers.length, 1)
  assert.equal((await del(r.base, number, key)).status, 204)
  assert.deepEqual(rowsIn(r), [], 'its key removes the row too')
  assert.deepEqual((await listOf(r.base)).json.computers, [])
  assert.deepEqual(await statusOf(r.base, [number]), { [number]: { state: 'gone' } })
})

test('rows outlive their reports only when shown: after 90 days, after the reader’s Delete; then the key, or Leave out, removes them', async () => {
  const r = await start()
  const pc = (maker, model) => check({}, { computer: { maker, model } })
  const shown = (await sendReport(r.base, pc('Acer', 'Swift 3'))).json
  const waiting = (await sendReport(r.base, pc('Lenovo', 'ThinkPad X13'))).json
  const left = (await sendReport(r.base, pc('HP', 'EliteBook 840'))).json
  const b = browser(r.base)
  await signIn(b)
  const csrf = csrfOf(await b.go('/computers'))
  await b.go(`/computer/${shown.number}`, { do: 'show', csrf })
  await b.go(`/computer/${left.number}`, { do: 'leave-out', csrf })

  clock += 91 * DAY
  r.purge()
  assert.deepEqual(Object.values(await statusOf(r.base, [shown.number, waiting.number, left.number])), [{ state: 'gone' }, { state: 'gone' }, { state: 'gone' }])
  assert.deepEqual(rowsIn(r), [`${shown.number}.json`], 'only the shown row stays')
  assert.deepEqual((await listOf(r.base)).json.computers.map(c => c.model), ['Swift 3'])

  // The reader deletes a report whose row is on the list: the row stays, said so on the page
  const second = (await sendReport(r.base, pc('Dell', 'XPS 13'))).json
  await signIn(b) // (91 days on, the session is long gone)
  const csrf2 = csrfOf(await b.go('/computers'))
  await b.go(`/computer/${second.number}`, { do: 'show', csrf: csrf2 })
  assert.equal((await b.go(`/report/${second.number}`, { do: 'delete', sure: 'yes', csrf: csrf2 })).status, 303)
  assert.deepEqual((await listOf(r.base)).json.computers.map(c => c.model).sort(), ['Swift 3', 'XPS 13'])
  assert.match((await b.go('/computers')).text, new RegExp(`${second.number}, gone`))
  // Left out once its report is gone: nothing keeps it
  await b.go(`/computer/${second.number}`, { do: 'leave-out', csrf: csrf2 })
  assert.deepEqual(rowsIn(r), [`${shown.number}.json`])

  // After a restart the rows are read back
  await r.close()
  const again = await start({ dataDir: r.dataDir })
  assert.deepEqual((await listOf(again.base)).json.computers.map(c => c.model), ['Swift 3'])
  // The key still removes a shown row whose report is gone; a wrong key gets the same 404
  assert.equal((await del(again.base, shown.number, waiting.key)).status, 404)
  assert.equal((await del(again.base, shown.number, shown.key)).status, 204)
  assert.deepEqual(rowsIn(again), [])
  assert.equal((await del(again.base, shown.number, shown.key)).status, 404, 'and then it is gone')
})

test('only GET /v1/computers has CORS, for https://zirah.org alone, never what the visitor names', async () => {
  const r = await start()
  const evil = await get(r.base, '/v1/computers', { headers: { Origin: 'https://evil.example' } })
  assert.equal(evil.status, 200)
  assert.equal(evil.headers.get('access-control-allow-origin'), 'https://zirah.org')
  for (const [method, p] of [['OPTIONS', '/v1/computers'], ['POST', '/v1/computers'], ['DELETE', '/v1/computers'], ['GET', '/v1/computers/R-00000'], ['GET', '/v1/reports']]) {
    const res = await get(r.base, p, { method, headers: { Origin: 'https://zirah.org' } })
    assert.deepEqual([res.status, res.json], [404, { error: 'not found' }], `${method} ${p}`)
    assert.equal(res.headers.get('access-control-allow-origin'), null, `${method} ${p}`)
  }
  const sent = await sendReport(r.base, check(), { headers: { Origin: 'https://zirah.org' } })
  assert.equal(sent.headers.get('access-control-allow-origin'), null, 'sending has none')
})

// ---------- Privacy: last, so it sees everything the other tests did ----------

test('no address, address code or report text in logs or files; no CORS headers; no access log', async () => {
  const r = await start()
  const res = await sendReport(r.base, crash({ text: 'UNIQUE-REPORT-WORDS' }), { address: '192.0.2.77' })
  assert.equal(res.headers.get('access-control-allow-origin'), null)
  const preflight = await fetch(`${r.base}/v1/reports`, { method: 'OPTIONS', headers: { Origin: 'https://evil.example' } })
  assert.equal(preflight.headers.get('access-control-allow-origin'), null)
  for (const line of printed) {
    assert.doesNotMatch(line, /127\.0\.0\.1|::1|198\.51\.100\.|203\.0\.113\.|192\.0\.2\./, 'no address in the log')
    assert.ok(!line.includes('UNIQUE-REPORT-WORDS') && !line.includes('Paint closed') && !line.includes('CHECK-TEXT-WORDS'), 'no report text in the log')
  }
  // Every file any receiver wrote: no addresses anywhere, and nothing but report files.
  for (const dir of dataDirs) {
    for (const entry of fs.readdirSync(dir, { recursive: true })) {
      const file = path.join(dir, entry)
      if (!fs.statSync(file).isFile()) continue
      assert.match(entry, /(^config\.json$)|(^(reports|computers)\/R-[0-9A-Z]{5}\.json$)/)
      const text = fs.readFileSync(file, 'utf8')
      for (const address of [...usedAddresses, '127.0.0.1', '192.0.2.77']) assert.ok(!text.includes(address), `${address} in ${entry}`)
      // A row for the list holds only what the list shows, its state and the key's hash
      if (entry.startsWith('computers')) {
        assert.deepEqual(Object.keys(JSON.parse(text)), ['number', 'state', 'made', 'maker', 'model', 'cpu', 'gpu', 'wifi', 'zirah', 'arch', 'parts', 'keyHash'])
        assert.ok(!text.includes('CHECK-TEXT-WORDS') && !text.includes('16 GB') && !text.includes('addon:'), `report text in ${entry}`)
      }
    }
  }
})

test('Download all, selected, a group or a report, after signing in; nothing changes', async () => {
  const r = await start()
  const a = (await sendReport(r.base, crash({ text: 'one' }))).json.number
  clock += 60_000
  const b = (await sendReport(r.base, problem())).json.number
  const anon = browser(r.base)
  const away = await anon.go('/download?all=1')
  assert.deepEqual([away.status, away.location], [303, '/'])
  const br = browser(r.base)
  const list = await signIn(br)
  assert.match(list.text, /action="\/download"/)
  assert.match(list.text, /href="\/download\?all=1">Download all</)
  const all = await br.go('/download?all=1')
  assert.equal(all.status, 200)
  assert.match(all.headers.get('content-disposition'), /^attachment; filename="zirah-reports-[0-9-]+\.json"$/)
  const file = JSON.parse(all.text)
  assert.deepEqual(file.reports.map(x => x.number), [b, a])
  assert.ok(file.reports.every(x => !('keyHash' in x)))
  assert.equal(file.reports[1].text, 'one')
  assert.deepEqual(JSON.parse((await br.go(`/download?r=${a}`)).text).reports.map(x => x.number), [a])
  const g = readFile(r, b).group
  assert.deepEqual(JSON.parse((await br.go(`/download?g=${g}`)).text).reports.map(x => x.number), [b])
  assert.equal((await br.go('/download')).status, 400)
  assert.equal((await br.go('/download?g=0123456789abcdef')).status, 404)
  assert.equal(readFile(r, a).state, 'sent')
})
