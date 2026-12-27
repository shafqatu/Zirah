// SPDX-License-Identifier: GPL-3.0-or-later
// The rules both coats share (rules.mjs, pages.mjs). Run: node --test src/problems/receiver/

import { test } from 'node:test'
import assert from 'node:assert/strict'
import crypto from 'node:crypto'
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import {
  LIMITS, MINUTE, HOUR, DAY, HttpError, NUMBER_RE, checkReport, groupOf, newNumber, newKey, hashKey, keyFromHeader,
  keyMatches, makeRecord, checkStatusAsk, statusOf, isExpired, oldestKept, expiresAt, planAction, changeFor, applyChange,
  buildGroups, groupsView, oneHome, makeAddressCoder, makeFloodCounter, jsonFrom, utf8, parseJson, b64url, fromB64url,
  sameText, toMinute, pickedFrom, downloadFile, forReader, DOWNLOAD,
} from './rules.mjs'
import { html, raw, groupsPage, groupPage, reportPage, layout } from './pages.mjs'

const HERE = path.dirname(fileURLToPath(import.meta.url))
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
const form = fields => new URLSearchParams(fields)

test('the shared files need nothing that Cloudflare lacks: no node: modules, no packages', () => {
  const importsOf = file => [...fs.readFileSync(path.join(HERE, file), 'utf8').matchAll(/^\s*import\s[^'"]*['"]([^'"]+)['"]/gm)].map(m => m[1])
  assert.deepEqual(importsOf('rules.mjs'), [])
  assert.deepEqual(importsOf('pages.mjs'), ['./rules.mjs'])
  assert.deepEqual(importsOf('access.mjs'), ['./rules.mjs'])
  assert.deepEqual(importsOf('worker.js'), ['cloudflare:workers', './rules.mjs', './pages.mjs', './access.mjs'])
})

test('checkReport: the edges that are allowed, and some that are not', () => {
  assert.equal(checkReport(crash()), null)
  assert.equal(checkReport(problem()), null)
  assert.equal(checkReport(crash({ text: 'x'.repeat(60_000), frames: Array(32).fill('f'.repeat(200)) })), null)
  assert.equal(checkReport(crash({ signal: 'signal 64' })), null)
  assert.equal(checkReport(crash({ sentBy: 'itself', consent: { since: '2026-12-01T09:30:00+05:00', words: 1 } })), null)
  assert.equal(checkReport(crash({ text: 'x'.repeat(60_001) })), 'text must be 1 to 60000 characters')
  assert.equal(checkReport(crash({ signal: 'signal 65' })), 'signal is not a crash signal')
  assert.equal(checkReport(crash({ sentBy: 'itself' })), 'consent is needed when sentBy is "itself"')
  assert.equal(checkReport(crash({ __proto__: null, extra: 1 })), 'unknown field "extra"')
  assert.equal(checkReport(JSON.parse('{"__proto__":{"x":1}}')), 'unknown field "__proto__"')
  assert.equal(checkReport(problem({ problemKind: 'ugly' })), 'problemKind must be one of doesnt-work, looks-wrong, too-slow, closed-or-froze, idea')
  assert.equal(checkReport([]), 'the body must be a JSON object')
})

test('groups are what they always were: SHA-256 of app + signal + 3 frames, or app + problem kind', async () => {
  const old = r => sha256(JSON.stringify(r.kind === 'crash'
    ? ['crash', r.app.id, r.signal ?? '', ...(r.frames ?? []).slice(0, 3)] : ['problem', r.app.id, r.problemKind])).slice(0, 16)
  for (const r of [crash(), crash({ signal: undefined, frames: undefined }), crash({ frames: ['ä', 'ß'] }), problem(), problem({ problemKind: 'idea' })]) {
    assert.equal(await groupOf(r), old(r))
  }
  assert.equal(await groupOf(crash({ frames: [...crash().frames.slice(0, 3), 'other'] })), await groupOf(crash()))
  assert.notEqual(await groupOf(crash({ signal: 'SIGABRT' })), await groupOf(crash()))
})

test('numbers: R- and five Crockford letters, never one that is taken, every letter as likely', () => {
  const seen = new Set()
  for (let i = 0; i < 2000; i++) {
    const n = newNumber(() => false)
    assert.match(n, NUMBER_RE)
    for (const ch of n.slice(2)) seen.add(ch)
  }
  assert.equal(seen.size, 32)
  const taken = new Set()
  let asked = 0
  const n = newNumber(x => { asked++; if (asked < 5) { taken.add(x); return true } return taken.has(x) })
  assert.ok(!taken.has(n) && asked >= 5)
})

test('delete keys: 43 random characters, kept only as SHA-256, compared whole', async () => {
  const key = newKey()
  assert.match(key, /^[A-Za-z0-9_-]{43}$/)
  assert.notEqual(newKey(), key)
  assert.equal(await hashKey(key), sha256(key))
  const kept = await hashKey(key)
  assert.equal(await keyMatches(key, kept), true)
  assert.equal(await keyMatches(newKey(), kept), false)
  assert.equal(await keyMatches('', kept), false)
  assert.equal(await keyMatches('', sha256('')), false, 'an empty key never matches')
  assert.equal(await keyMatches(key, undefined), false, 'no report')
  assert.equal(keyFromHeader(`Key ${key}`), key)
  for (const h of [`Bearer ${key}`, `key ${key}`, `Key ${'a'.repeat(101)}`, 'Key a b', 'Key ', '', null, undefined]) assert.equal(keyFromHeader(h), '')
  assert.equal(sameText('abc', 'abc'), true)
  assert.equal(sameText('abc', 'abd'), false)
  assert.equal(sameText('abc', 'ab'), false)
})

test('the stored report: what came, then what the receiver adds, in that order', () => {
  const now = Date.parse('2026-12-21T12:00:59.999Z')
  const r = makeRecord('R-7K3F2', now, crash(), 'h', 'g')
  assert.deepEqual(Object.keys(r), ['number', 'received', ...Object.keys(crash()), 'keyHash', 'group', 'state', 'fixedIn'])
  assert.equal(r.received, '2026-12-21T12:00Z')
  assert.equal(toMinute(now), '2026-12-21T12:00Z')
  assert.deepEqual([r.state, r.fixedIn], ['sent', null])
  assert.deepEqual(statusOf(r), { state: 'sent', fixedIn: null })
  assert.deepEqual(statusOf(undefined), { state: 'gone' })
})

test('status questions: the same words for the same mistakes', () => {
  assert.equal(checkStatusAsk({ numbers: [] }), null)
  assert.equal(checkStatusAsk({ numbers: Array(50).fill('R-00000') }), null)
  assert.equal(checkStatusAsk({ numbers: Array(51).fill('R-00000') }), 'at most 50 numbers at a time')
  assert.equal(checkStatusAsk({ numbers: ['R-ILOU0'] }), 'numbers look like R-7K3F2')
  assert.equal(checkStatusAsk({ numbers: [5] }), 'numbers look like R-7K3F2')
  for (const bad of [null, [], {}, { numbers: 'R-00000' }, { numbers: [], more: 1 }]) assert.equal(checkStatusAsk(bad), 'send {"numbers":[…]}')
})

test('bodies: the type first, then the size, then the JSON', () => {
  const status = got => { try { jsonFrom(got); return 200 } catch (e) { assert.ok(e instanceof HttpError); return e.status } }
  assert.equal(status({ type: 'text/plain', tooLarge: true, text: null }), 415)
  assert.equal(status({ type: 'application/json', tooLarge: true, text: null }), 413)
  assert.equal(status({ type: 'application/json; charset=utf-8', tooLarge: false, text: '{' }), 400)
  assert.equal(status({ type: 'application/json', tooLarge: false, text: null }), 400, 'bytes that were not UTF-8')
  assert.equal(status({ type: 'Application/JSON', tooLarge: false, text: '{"a":1}' }), 200)
  assert.equal(status({ type: 'application/jsonx', tooLarge: false, text: '{}' }), 415)
  assert.deepEqual(jsonFrom({ type: 'application/json', text: '{"a":[1]}' }), { a: [1] })
  assert.equal(utf8(new Uint8Array([0xff, 0xfe])), null)
  assert.equal(utf8(new TextEncoder().encode('ä')), 'ä')
  assert.throws(() => parseJson(''), { status: 400, message: 'the body is not valid JSON' })
})

test('the 90-day rule, said three ways that agree', () => {
  const received = '2026-09-22T10:15Z'
  const at = Date.parse(received) + 90 * DAY
  assert.equal(isExpired(received, at), false, 'exactly 90 days: still kept')
  assert.equal(isExpired(received, at + 1), true)
  assert.equal(isExpired(received, expiresAt(received)), true)
  assert.equal(expiresAt(received) - at, MINUTE)
  assert.equal(isExpired('not a date', at), true)
  // received < oldestKept(now) is the same rule as isExpired, for times to the minute
  for (let m = -3; m <= 3; m++) {
    const r = toMinute(Date.parse(received) + m * MINUTE)
    for (const now of [at - 1, at, at + 1, at + 59_999, at + MINUTE, at + MINUTE + 1]) {
      assert.equal(r < oldestKept(now), isExpired(r, now), `${r} at ${new Date(now).toISOString()}`)
    }
  }
})

test('actions: what Mark read, Mark fixed and Delete do, for one report and for a group', () => {
  assert.throws(() => planAction(form({ do: 'delete' })), { status: 400, message: 'Tick “Yes, delete” first.' })
  assert.throws(() => planAction(form({ do: 'fixed', version: '<0.9.7>' })), { status: 400, message: 'Write the version it is fixed in, like 0.9.7.' })
  assert.throws(() => planAction(form({ do: 'burn' })), { status: 400, message: 'Unknown action.' })
  assert.deepEqual(planAction(form({ do: 'fixed', version: ' 0.9.7 ' })), { what: 'fixed', version: '0.9.7' })
  assert.deepEqual(changeFor(planAction(form({ do: 'delete', sure: 'yes' })), true), { remove: true })
  const reports = () => ({ sent: { state: 'sent', fixedIn: null }, read: { state: 'read', fixedIn: null }, fixed: { state: 'fixed', fixedIn: '0.9.6' } })
  const read = planAction(form({ do: 'read' }))
  const group = reports()
  for (const r of Object.values(group)) applyChange(r, changeFor(read, false))
  assert.deepEqual(group, { sent: { state: 'read', fixedIn: null }, read: { state: 'read', fixedIn: null }, fixed: { state: 'fixed', fixedIn: '0.9.6' } })
  const one = reports().fixed
  assert.equal(applyChange(one, changeFor(read, true)), true)
  assert.deepEqual(one, { state: 'read', fixedIn: null }, 'on one report, Mark read undoes "fixed"')
  const all = reports()
  for (const r of Object.values(all)) applyChange(r, changeFor(planAction(form({ do: 'fixed', version: '0.9.7' })), false))
  assert.ok(Object.values(all).every(r => r.state === 'fixed' && r.fixedIn === '0.9.7'))
})

test('groups for the reading page: newest first, filters, a limit', () => {
  const at = m => toMinute(Date.parse('2026-12-21T12:00Z') + m * MINUTE)
  const rs = [
    { number: 'R-00001', group: 'a', state: 'sent', received: at(1), app: { id: 'p', name: 'Paint old' } },
    { number: 'R-00002', group: 'a', state: 'fixed', received: at(5), app: { id: 'p', name: 'Paint' } },
    { number: 'R-00003', group: 'b', state: 'read', received: at(3), app: { id: 'f', name: 'Files' } },
    { number: 'R-00004', group: 'c', state: 'sent', received: at(2), app: { id: 'p', name: 'Paint' } },
  ]
  const groups = buildGroups(rs)
  assert.deepEqual(groups.map(g => [g.id, g.count, g.newest, g.sample.number]), [['a', 2, at(5), 'R-00002'], ['b', 1, at(3), 'R-00003'], ['c', 1, at(2), 'R-00004']])
  assert.deepEqual(groups[0].counts, { sent: 1, read: 0, fixed: 1 })
  assert.deepEqual(groupsView(groups).apps, [['p', 'Paint'], ['f', 'Files']])
  assert.deepEqual(groupsView(groups, { app: 'p' }).shown.map(g => g.id), ['a', 'c'])
  assert.deepEqual(groupsView(groups, { state: 'read' }).shown.map(g => g.id), ['b'])
  assert.deepEqual(groupsView(groups, { state: 'nonsense' }).shown.length, 3)
  const limited = groupsView(groups, { limit: 1 })
  assert.deepEqual([limited.shown.map(g => g.id), limited.hidden], [['a'], 2])
})

test('pages escape everything and point under their base', () => {
  assert.equal(String(html`<p>${'<b>&"\''}</p>${raw('<i>')}`), '<p>&lt;b&gt;&amp;&quot;&#39;</p><i>')
  const r = { ...makeRecord('R-7K3F2', Date.now(), crash({ app: { id: 'org.zirah.Paint', name: '<b>P</b>', version: '1' }, text: '<script>' }), 'h', '0123456789abcdef') }
  const opts = { base: '/read', csrf: 'TOKEN', signOutUrl: '/cdn-cgi/access/logout' }
  const page = String(reportPage(r, opts))
  assert.match(page, /<a href="\/read\/">Zirah reports<\/a><a href="\/cdn-cgi\/access\/logout">Sign out<\/a>/)
  assert.match(page, /action="\/read\/report\/R-7K3F2"/)
  assert.match(page, /href="\/read\/group\/0123456789abcdef"/)
  assert.doesNotMatch(page, /<b>P|<script>|action="\/sign-out"/)
  const g = String(groupPage({ id: 'g', sample: r, counts: { sent: 2, read: 0, fixed: 0 }, reports: [r], total: 2 }, opts))
  assert.match(g, /The newest 1 of 2\./)
  assert.match(g, /2 reports/)
  const list = String(groupsPage({ apps: [], shown: [], hidden: 3, totalReports: 0, totalGroups: 0 }, opts))
  assert.match(list, /And 3 older groups/)
  assert.match(list, /action="\/read\/"/)
  assert.match(String(layout('x', '', { csrf: 'T' })), /<form method="post" action="\/sign-out">/, 'the Node coat keeps its own sign-out form')
})

test('IPv6: a whole /64 is one home; IPv4 is itself', () => {
  assert.equal(oneHome('203.0.113.5'), '203.0.113.5')
  assert.equal(oneHome('::ffff:203.0.113.5'), '203.0.113.5')
  assert.equal(oneHome('2001:db8:1:2:aaaa::1'), '2001:db8:1:2::')
  assert.equal(oneHome('2001:db8:1:2::9'), '2001:db8:1:2::')
  assert.equal(oneHome('2001:0db8:0001:0002:ffff:ffff:ffff:ffff'), '2001:db8:1:2::')
  assert.equal(oneHome('2001:db8::1'), '2001:db8:0:0::')
  assert.notEqual(oneHome('2001:db8:1:3::1'), oneHome('2001:db8:1:2::1'))
  assert.equal(oneHome(''), '')
})

test('flood counts: by HMAC with a salt of this hour only; a new salt drops every count', async () => {
  let clock = 0
  const coder = makeAddressCoder(() => clock)
  const a = await coder.code('203.0.113.5')
  assert.match(a, /^[A-Za-z0-9_-]{43}$/)
  assert.equal(await coder.code('203.0.113.5'), a, 'the same within the hour')
  assert.notEqual(await coder.code('203.0.113.6'), a)
  assert.notEqual(await makeAddressCoder(() => clock).code('203.0.113.5'), a, 'every salt is new')
  clock += HOUR
  assert.notEqual(await coder.code('203.0.113.5'), a, 'and changes after an hour')

  const flood = makeFloodCounter(() => clock, 3)
  for (let i = 0; i < 3; i++) assert.equal(await flood.take('203.0.113.5'), true)
  assert.equal(await flood.take('203.0.113.5'), false)
  assert.equal(await flood.take('203.0.113.6'), true)
  clock += HOUR - 1
  assert.equal(await flood.take('203.0.113.5'), false)
  clock += 1
  assert.equal(await flood.take('203.0.113.5'), true, 'a new hour')
  assert.equal(flood.size, 1)
  flood.rotate()
  assert.equal(flood.size, 0)
  assert.equal(LIMITS.reportsPerHour, 20)
  assert.equal(LIMITS.statusPerHour, 120)
  assert.equal(LIMITS.maxReports, 10_000)
})

test('base64url both ways', () => {
  for (const n of [0, 1, 2, 3, 31, 32, 33]) {
    const bytes = crypto.randomBytes(n)
    assert.equal(b64url(bytes), bytes.toString('base64url'))
    assert.deepEqual(Buffer.from(fromB64url(b64url(bytes))), bytes)
  }
})

test('downloads: what may be picked, and a file that keeps to its size', () => {
  const q = text => pickedFrom(new URLSearchParams(text))
  assert.deepEqual(q('all=1'), { all: true, groups: [], reports: [] })
  assert.deepEqual(q('g=0123456789abcdef&g=0123456789abcdef&r=R-7K3F2'), { all: false, groups: ['0123456789abcdef'], reports: ['R-7K3F2'] })
  for (const odd of ['', 'all=yes', 'g=xyz', 'g=0123456789ABCDEF', 'r=R-0000I', 'r=../R-7K3F2', 'g=0123456789abcdef&r=nope'])
    assert.equal(q(odd), null, odd)
  assert.equal(q(Array.from({ length: DOWNLOAD.picks + 1 }, (_, i) => `g=${i.toString(16).padStart(16, '0')}`).join('&')), null, 'too many')

  assert.deepEqual(forReader({ number: 'R-7K3F2', keyHash: 'secret-ish', text: 'x' }), { number: 'R-7K3F2', text: 'x' })
  const reports = ['R-00003', 'R-00002', 'R-00001'].map(number => ({ number, received: '2026-12-27T19:40Z', text: 'a'.repeat(1000) }))
  const all = downloadFile(reports, { now: '2026-12-28T01:04:05.000Z', picked: { all: true, groups: [], reports: [] } })
  const file = JSON.parse(all.text)
  assert.equal(all.name, 'zirah-reports-2026-12-28-0104.json')
  assert.deepEqual([file.zirahReports, file.picked, file.count, file.leftOut], [1, 'all', 3, 0])
  assert.deepEqual(file.reports.map(r => r.number), ['R-00003', 'R-00002', 'R-00001'], 'in the order given (newest first)')
  const small = downloadFile(reports, { now: '2026-12-28T01:04:05.000Z', picked: { all: false, groups: ['0123456789abcdef'], reports: [] }, limit: 2500 })
  assert.deepEqual([small.count, small.leftOut, JSON.parse(small.text).reports.length], [2, 1, 2], 'what doesn\u2019t fit is counted, not cut')
  assert.deepEqual(JSON.parse(small.text).picked, { groups: ['0123456789abcdef'], reports: [] })
})
