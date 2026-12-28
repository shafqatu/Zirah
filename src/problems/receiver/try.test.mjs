// SPDX-License-Identifier: GPL-3.0-or-later
// try.mjs, the command the keeper runs after putting the receiver up: against receiver.mjs
// on this computer, and against worker.js behind a stand-in for Cloudflare's edge (with and
// without Access in front). Run: node --test src/problems/receiver/

import { test, after } from 'node:test'
import assert from 'node:assert/strict'
import crypto from 'node:crypto'
import fs from 'node:fs'
import path from 'node:path'
import { tryReceiver } from './try.mjs'
import { startReceiver, hashPassword, base32Encode } from './receiver.mjs'
import { loadWorker, makeNamespace, makeLimiter } from './stand-ins.mjs'

const { default: worker, Reports } = await loadWorker()
const dirs = []
after(() => { for (const d of dirs) fs.rmSync(d, { recursive: true, force: true }) })

// Cloudflare's edge in front of the Worker: Access asks for a sign-in on the paths it covers.
function edge({ access = ['/read'] } = {}) {
  const env = { HOST: 'reports.zirah.org', ACCESS_TEAM: 'zirah-test', ACCESS_AUD: 'f0'.repeat(32), JURISDICTION: 'eu', READERS: 'reader@example.org' }
  env.REPORTS = makeNamespace(Reports, env)
  env.REPORT_DOOR = makeLimiter()
  env.ASK_DOOR = makeLimiter()
  const fetch = async (url, init = {}) => {
    const u = new URL(url)
    if (u.host !== 'reports.zirah.org') throw new TypeError('fetch failed', { cause: { code: 'ENOTFOUND' } })
    const covered = access.some(p => p === '' || u.pathname === p || u.pathname.startsWith(p + '/'))
    if (covered) {
      return new Response(null, { status: 302, headers: { Location: `https://zirah-test.cloudflareaccess.com/cdn-cgi/access/login/reports.zirah.org?redirect_url=${encodeURIComponent(u.pathname)}` } })
    }
    return worker.fetch(new Request(url, { ...init, headers: { ...init.headers, 'cf-connecting-ip': '192.0.2.10' } }), env)
  }
  return { env, fetch }
}

function listen() {
  const lines = []
  return { lines, say: line => lines.push(line) }
}

test('against receiver.mjs on this computer: sends, asks, deletes, asks again; a check and its row; the public list', async () => {
  const dir = fs.mkdtempSync(path.join(process.env.TMPDIR || '/tmp', 'zirah-try-'))
  dirs.push(dir)
  const r = await startReceiver({
    port: 0, host: '127.0.0.1', dataDir: dir, readerPasswordHash: hashPassword('a long password for this test'),
    totpSecret: base32Encode(crypto.randomBytes(20)), publicUrl: 'http://localhost:8080',
  })
  try {
    const out = listen()
    assert.equal(await tryReceiver(`http://127.0.0.1:${r.port}/`, out), true, out.lines.join('\n'))
    assert.match(out.lines[0], /^ok {4}sent a test report, number R-[0-9A-Z]{5}$/)
    assert.match(out.lines.join('\n'), /ok {4}asked its state: 200 \{"state":"sent","fixedIn":null\}\nok {4}deleted it with its key: 204\nok {4}asked again: \{"state":"gone"\}/)
    assert.match(out.lines.join('\n'), /ok {4}sent a test check of a computer for the list, number R-[0-9A-Z]{5}\nok {4}deleted it and its row with its key: 204\n/)
    assert.match(out.lines.join('\n'), /ok {4}the public list answers: 0 computers shown, readable by https:\/\/zirah\.org, public, max-age=300/)
    assert.match(out.lines.join('\n'), /note {2}\/read\/: no reading page there/)
    assert.deepEqual(fs.readdirSync(path.join(dir, 'reports')), [], 'nothing left behind')
    assert.deepEqual(fs.readdirSync(path.join(dir, 'computers')), [], 'no row left behind')
  } finally { await r.close() }
})

test('against the Worker with Access in front of /read: all good', async () => {
  const e = edge(), out = listen()
  assert.equal(await tryReceiver('https://reports.zirah.org', { fetch: e.fetch, say: out.say }), true, out.lines.join('\n'))
  assert.equal(out.lines.filter(l => l.startsWith('ok  ')).length, 9, out.lines.join('\n'))
  assert.match(out.lines.join('\n'), /ok {4}\/read\/group\/0123456789abcdef asks for a Cloudflare Access sign-in/)
  assert.match(out.lines.join('\n'), /ok {4}the public list answers: 0 computers shown, readable by https:\/\/zirah\.org, public, max-age=300/)
  assert.equal(e.env.REPORTS.only().storage.db.prepare('SELECT COUNT(*) AS n FROM reports').get().n, 0, 'nothing left behind')
  assert.equal(e.env.REPORTS.only().storage.db.prepare('SELECT COUNT(*) AS n FROM computers').get().n, 0, 'no row left behind')
})

test('without Access in front: the Worker refuses by itself, and try.mjs says Access is missing', async () => {
  const e = edge({ access: [] }), out = listen()
  assert.equal(await tryReceiver('https://reports.zirah.org', { fetch: e.fetch, say: out.say }), true)
  assert.match(out.lines.join('\n'), /note {2}\/read\/ is refused by the receiver itself, but Cloudflare Access doesn't ask for a sign-in/)
})

test('Access in front of /v1 too: try.mjs fails and says what to fix', async () => {
  const e = edge({ access: [''] }), out = listen()
  assert.equal(await tryReceiver('https://reports.zirah.org', { fetch: e.fetch, say: out.say }), false)
  assert.match(out.lines[0], /^FAIL {2}sending was sent on \(302\).*Cloudflare Access is in front of \/v1\/: the Access application must cover \/read only\.$/)
})

test('a receiver older than the check fails and says so', async () => {
  const e = edge()
  // Stands in for a receiver from before 0.9.12: it refuses kind "check" and has no list
  const old = async (url, init = {}) => {
    const u = new URL(url)
    if (u.pathname === '/v1/reports' && init.method === 'POST' && JSON.parse(init.body).kind === 'check') {
      return new Response(JSON.stringify({ error: 'kind must be "crash" or "problem"' }), { status: 400, headers: { 'Content-Type': 'application/json' } })
    }
    if (u.pathname === '/v1/computers') return new Response(JSON.stringify({ error: 'not found' }), { status: 404 })
    return e.fetch(url, init)
  }
  const out = listen()
  assert.equal(await tryReceiver('https://reports.zirah.org', { fetch: old, say: out.say }), false)
  assert.match(out.lines.join('\n'), /FAIL {2}sending a check answered 400 .*: this receiver is older than the check of a computer/)
  assert.match(out.lines.join('\n'), /FAIL {2}the public list answered 404/)
})

test('a reading page that opens without a sign-in fails loudly; an address that isn’t there fails', async () => {
  const e = edge({ access: [] })
  const open = async (url, init) => new URL(url).pathname.startsWith('/read') ? new Response('<h1>Reports</h1>', { status: 200 }) : e.fetch(url, init)
  const out = listen()
  assert.equal(await tryReceiver('https://reports.zirah.org', { fetch: open, say: out.say }), false)
  assert.match(out.lines.join('\n'), /FAIL {2}\/read\/ opened without a sign-in!/)
  const gone = listen()
  assert.equal(await tryReceiver('https://nowhere.example', { fetch: e.fetch, say: gone.say }), false)
  assert.match(gone.lines[0], /^FAIL {2}couldn't reach https:\/\/nowhere\.example \(ENOTFOUND\)$/)
})
