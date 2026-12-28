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
  CHECK_PARTS, VERDICTS, CHECK_APP, LIST, LIST_HEADERS, wantsRow, listRow, publicRow, computersFile, planRowAction, rowStays,
} from './rules.mjs'
import { html, raw, groupsPage, groupPage, reportPage, layout, computersPage } from './pages.mjs'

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
// What Zirah Doctor's check of a computer sends (CONTRACT.md, "A check of a computer")
const check = (over = {}, inner = {}) => ({
  format: 1, kind: 'check', sentBy: 'person', app: { id: 'org.zirah.Doctor', name: 'Zirah Doctor', version: '0.9.12' },
  zirah: '0.9.12', arch: 'x86-64', text: 'Zirah check · format 1\nWi-Fi: works', ...over,
  check: {
    computer: { maker: 'Acer', model: 'Predator PH16-71', cpu: 'Intel Core i7-13700HX', memory: '16 GB', gpu: ['NVIDIA GeForce RTX 4060 Laptop', 'Intel UHD'], wifi: 'Intel Wi-Fi 6 AX200', chassis: 'laptop' },
    parts: Object.fromEntries(CHECK_PARTS.map((k, i) => [k, VERDICTS[i % VERDICTS.length]])),
    steps: ['addon:nvidia', 'radio-on'], list: true, ...inner,
  },
})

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

// ---------- A check of a computer, and the public list ----------

test('a check: its kind, its app, and its "check" object, strictly', () => {
  assert.deepEqual(CHECK_PARTS, ['wifi', 'bluetooth', 'speakers', 'mic', 'camera', 'graphics', 'touchpad', 'keys', 'sleep', 'battery', 'fingerprint', 'disk', 'secureboot', 'printers'])
  assert.deepEqual(VERDICTS, ['works', 'step', 'notyet', 'nothere', 'untried'])
  assert.equal(CHECK_APP, 'org.zirah.Doctor')
  assert.equal(checkReport(check()), null)
  assert.equal(checkReport(check({}, { list: false, steps: [] })), null)
  assert.equal(checkReport(check({}, { computer: {}, parts: { wifi: 'works' } })), null, 'a computer that says nothing about itself')
  assert.equal(checkReport(check({}, { computer: { maker: 'm'.repeat(80), model: '', gpu: [] } })), null)
  assert.equal(checkReport(check({}, { steps: Array(14).fill('addon:printer-drivers') })), null)
  assert.equal(checkReport(check({ app: { id: 'org.zirah.Doctor', name: 'Zirah Doctor', version: '' } })), null)

  const no = (body, words) => assert.equal(checkReport(body), words, JSON.stringify(body).slice(0, 200))
  no(check({ kind: 'test' }), 'kind must be "crash", "problem" or "check"')
  no(check({ app: { id: 'org.zirah.Problems', name: 'Problem reports', version: '' } }), 'app.id must be org.zirah.Doctor for a check')
  no(check({ sentBy: 'itself', consent: { since: '2026-12-01T09:30:00+05:00', words: 1 } }), 'a check is sent only by the person')
  no(check({ consent: { since: '2026-12-01T09:30:00+05:00', words: 1 } }), 'a check is sent only by the person')
  no(check({ problemKind: 'idea' }), 'problemKind is not for a check')
  no(check({ signal: 'SIGSEGV' }), 'signal is not for a check')
  no(check({ frames: [] }), 'frames is not for a check')
  no({ ...check(), check: undefined }, 'check must be an object')
  no(check({}, { serial: 'NXA1234' }), 'unknown field in check: "serial"')
  no(check({}, { computer: { maker: 'Acer', serial: 'NXA1234' } }), 'unknown field in check.computer')
  no(check({}, { computer: { maker: 'm'.repeat(81) } }), 'check.computer.maker must be one line of up to 80 characters')
  no(check({}, { computer: { model: 'two\nlines' } }), 'check.computer.model must be one line of up to 80 characters')
  no(check({}, { computer: { cpu: 7 } }), 'check.computer.cpu must be one line of up to 80 characters')
  no(check({}, { computer: { model: 'Swift \u202e3' } }), 'check.computer.model must be one line of up to 80 characters', 'no text turned around on the list')
  no(check({}, { computer: { maker: 'A\u200bcer' } }), 'check.computer.maker must be one line of up to 80 characters')
  no(check({}, { computer: { gpu: ['\u0085'] } }), 'check.computer.gpu must be at most 3 one-line names of up to 80 characters')
  assert.equal(checkReport(check({}, { computer: { maker: 'Lenovo', model: 'ThinkPad X1 Carbon Gen 11 — Ünïcode' } })), null)
  no(check({}, { computer: { wifi: 'w'.repeat(81) } }), 'check.computer.wifi must be one line of up to 80 characters')
  no(check({}, { computer: { gpu: ['a', 'b', 'c', 'd'] } }), 'check.computer.gpu must be at most 3 one-line names of up to 80 characters')
  no(check({}, { computer: { gpu: ['g'.repeat(81)] } }), 'check.computer.gpu must be at most 3 one-line names of up to 80 characters')
  no(check({}, { computer: { gpu: 'NVIDIA' } }), 'check.computer.gpu must be at most 3 one-line names of up to 80 characters')
  no(check({}, { computer: null }), 'check.computer must be an object')
  no(check({}, { parts: {} }), 'check.parts must give at least one part')
  no(check({}, { parts: { wifi: 'works', gps: 'works' } }), 'check.parts has no part "gps"')
  no(check({}, { parts: { wifi: 'fine' } }), 'each of check.parts must be one of works, step, notyet, nothere, untried')
  no(check({}, { parts: JSON.parse('{"__proto__":"works"}') }), 'check.parts has no part "__proto__"')
  no(check({}, { steps: Array(15).fill('bitlocker') }), 'check.steps must be at most 14 steps like "addon:nvidia"')
  no(check({}, { steps: ['Addon:NVIDIA'] }), 'check.steps must be at most 14 steps like "addon:nvidia"')
  no(check({}, { steps: ['a'.repeat(41)] }), 'check.steps must be at most 14 steps like "addon:nvidia"')
  no(check({}, { steps: 'addon:nvidia' }), 'check.steps must be at most 14 steps like "addon:nvidia"')
  no(check({}, { list: 'yes' }), 'check.list must be true or false')
  no(check({}, { list: undefined }), 'check.list must be true or false')
  no(crash({ check: check().check }), 'check is only for a check of a computer')
  no(problem({ check: check().check }), 'check is only for a check of a computer')
  no(check({ text: 'x'.repeat(60_001) }), 'text must be 1 to 60000 characters')
})

test('checks group by maker and model, however they are written, and apart from everything else', async () => {
  const pc = (maker, model) => check({}, { computer: { maker, model } })
  const g = await groupOf(check())
  assert.match(g, /^[0-9a-f]{16}$/)
  assert.equal(g, sha256(JSON.stringify(['check', 'acer', 'predator ph16-71'])).slice(0, 16))
  assert.equal(await groupOf(pc('ACER', '  Predator   PH16-71 ')), g)
  assert.equal(await groupOf(check({}, { parts: { wifi: 'notyet' }, list: false })), g, 'not by what worked')
  assert.notEqual(await groupOf(pc('Acer', 'Swift 3')), g)
  assert.notEqual(await groupOf(pc('', '')), g)
  assert.equal(await groupOf(pc('', '')), await groupOf(check({}, { computer: {} })), 'computers without a name are one group')
  assert.notEqual(await groupOf(pc('Files', '')), await groupOf(problem()))
})

test('a row for the list: only what the list shows, waiting until the reader looks', () => {
  const body = check()
  assert.equal(wantsRow(body), true)
  assert.equal(wantsRow(check({}, { list: false })), false)
  assert.equal(wantsRow(crash()), false)
  const row = listRow('R-7K3F2', Date.parse('2026-12-28T10:41:00Z'), body, 'HASH')
  assert.deepEqual(row, {
    number: 'R-7K3F2', state: 'waiting', made: '2026-12', maker: 'Acer', model: 'Predator PH16-71', cpu: 'Intel Core i7-13700HX',
    gpu: ['NVIDIA GeForce RTX 4060 Laptop', 'Intel UHD'], wifi: 'Intel Wi-Fi 6 AX200', zirah: '0.9.12', arch: 'x86-64',
    parts: body.check.parts, keyHash: 'HASH',
  })
  assert.ok(!('memory' in row) && !('chassis' in row) && !('text' in row) && !('steps' in row), 'nothing the list doesn\u2019t show')
  row.parts.wifi = 'changed'
  assert.equal(body.check.parts.wifi, 'works', 'a copy, not the body\u2019s own')
  const bare = listRow('R-7K3F3', Date.parse('2026-12-28T10:41:00Z'), check({}, { computer: {}, parts: { disk: 'works' } }), 'H')
  assert.deepEqual([bare.maker, bare.model, bare.cpu, bare.gpu, bare.wifi], ['', '', '', [], ''])
  assert.deepEqual(Object.keys(publicRow(row)), ['made', 'maker', 'model', 'cpu', 'gpu', 'wifi', 'zirah', 'arch', 'parts'])
})

test('the public list: shown rows only, newest month first, at most 2000, no numbers; CORS for zirah.org alone', () => {
  const row = (number, made, state) => ({ ...listRow(number, Date.parse(`${made}-15T12:00:00Z`), check(), 'H'), state })
  const rows = [row('R-00001', '2026-11', 'shown'), row('R-00002', '2026-12', 'waiting'), row('R-00003', '2026-12', 'shown'),
    row('R-00004', '2026-12', 'left-out'), row('R-00005', '2027-01', 'shown')]
  const file = computersFile(rows)
  assert.equal(file.format, 1)
  assert.deepEqual(file.computers.map(c => c.made), ['2027-01', '2026-12', '2026-11'])
  assert.ok(!JSON.stringify(file).includes('R-0000') && !JSON.stringify(file).includes('"H"') && !JSON.stringify(file).includes('state'))
  const many = Array.from({ length: LIST.rows + 5 }, (_, i) => row(`R-${String(i).padStart(5, '0')}`, '2026-12', 'shown'))
  assert.equal(computersFile(many).computers.length, 2000)
  assert.deepEqual(computersFile([]), { format: 1, computers: [] })
  assert.deepEqual(LIST_HEADERS, { 'Cache-Control': 'public, max-age=300', 'Access-Control-Allow-Origin': 'https://zirah.org' })

  assert.equal(planRowAction(form({ do: 'show' })), 'shown')
  assert.equal(planRowAction(form({ do: 'leave-out' })), 'left-out')
  assert.throws(() => planRowAction(form({ do: 'delete' })), e => e instanceof HttpError && e.status === 400)
  // When a report goes: only a shown row stays, and never when its key removed it
  assert.equal(rowStays({ state: 'shown' }, false), true)
  assert.equal(rowStays({ state: 'shown' }, true), false)
  assert.equal(rowStays({ state: 'waiting' }, false), false)
  assert.equal(rowStays({ state: 'left-out' }, false), false)
})

test('pages: a check shows "This computer" and its parts; the rows page escapes and has Show / Leave out', () => {
  const evil = check({}, { computer: { maker: '<b>Acer</b>', model: '"><script>', cpu: '<i>cpu' } })
  const r = makeRecord('R-7K3F2', Date.now(), evil, 'h', '0123456789abcdef')
  const opts = { base: '/read', csrf: 'TOKEN' }
  const page = String(reportPage(r, opts))
  assert.match(page, /<th>This computer<\/th><td>&lt;b&gt;Acer&lt;\/b&gt; &quot;&gt;&lt;script&gt;/)
  assert.match(page, /<th>Chips<\/th><td>&lt;i&gt;cpu<\/td>/)
  assert.match(page, /Wi-Fi: works/)
  assert.match(page, /Bluetooth: after a step/)
  assert.match(page, /<code>addon:nvidia<\/code>/)
  assert.match(page, /asked to be on the public list/)
  assert.doesNotMatch(page, /<b>Acer|<script>|<i>cpu|<th>Signal|<th>Problem/)
  const groups = String(groupsPage({ apps: [], shown: buildGroups([r]).map(g => ({ ...g, counts: g.counts })), totalReports: 1, totalGroups: 1, computers: { waiting: 2, shown: 1, 'left-out': 0 } }, opts))
  assert.match(groups, /This computer: &lt;b&gt;Acer/)
  assert.match(groups, /<a href="\/read\/computers"><b>Computers for the list<\/b><\/a>: 2 waiting to be looked at · 1 on the list · 0 left out/)
  assert.doesNotMatch(String(groupsPage({ apps: [], shown: [], totalReports: 0, totalGroups: 0 }, opts)), /Computers for the list/, 'no line while there are no rows')
  const g = String(groupPage({ id: r.group, sample: r, counts: { sent: 1, read: 0, fixed: 0 }, reports: [r], total: 1 }, opts))
  assert.match(g, /The newest check/)

  const row = { ...listRow('R-7K3F2', Date.now(), evil, 'H'), report: true }
  const gone = { ...listRow('R-7K3F3', Date.now(), check(), 'H'), state: 'shown', report: false }
  const rows = String(computersPage({ waiting: [row], shown: [gone], 'left-out': [], counts: { waiting: 1, shown: 1, 'left-out': 0 } }, opts))
  assert.doesNotMatch(rows, /<b>Acer<\/b>|<script>|<i>cpu|"H"/)
  assert.match(rows, /<b>&lt;b&gt;Acer&lt;\/b&gt; &quot;&gt;&lt;script&gt;<\/b>/)
  assert.match(rows, /<form method="post" action="\/read\/computer\/R-7K3F2"><input type="hidden" name="csrf" value="TOKEN"><input type="hidden" name="do" value="show"><button class="">Show<\/button><\/form>/)
  assert.match(rows, /action="\/read\/computer\/R-7K3F2">.*value="leave-out"><button class="plain">Leave out/)
  assert.match(rows, /<a href="\/read\/report\/R-7K3F2">R-7K3F2<\/a>/)
  assert.match(rows, /R-7K3F3, gone/)
  assert.equal((rows.match(/class="dot /g) ?? []).length, 28, '14 dots a row')
})
