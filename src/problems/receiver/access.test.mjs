// SPDX-License-Identifier: GPL-3.0-or-later
// The check of Cloudflare Access's token (access.mjs), with a key pair made here and a
// stand-in for the team's certs address. Run: node --test src/problems/receiver/

import { test } from 'node:test'
import assert from 'node:assert/strict'
import { makeAccessCheck, isReader, TEAM_RE } from './access.mjs'
import { makeTeam } from './stand-ins.mjs'
import { b64url } from './rules.mjs'

const MINUTE = 60_000, HOUR = 60 * MINUTE
const enc = s => new TextEncoder().encode(s)

async function setUp() {
  const clock = { now: Date.parse('2026-12-26T10:00:00Z') }
  const team = await makeTeam({ now: () => clock.now })
  const check = makeAccessCheck({ team: team.team, aud: team.aud, fetch: team.fetch, now: () => clock.now })
  return { clock, team, check }
}

test('a good token gives its claims; the keys are asked for once and kept', async () => {
  const { team, check } = await setUp()
  const claims = await check(await team.token())
  assert.equal(claims.email, 'reader@example.org')
  assert.deepEqual(claims.aud, [team.aud])
  for (let i = 0; i < 5; i++) assert.ok(await check(await team.token()))
  assert.equal(team.asked, 1)
  assert.ok(await check(await team.token({ aud: team.aud })), 'aud may be one text too')
  assert.ok(await check(await team.token({ aud: ['other', team.aud] })))
})

test('refused: another application, another team, expired, not yet valid', async () => {
  const { team, check } = await setUp()
  const s = Math.floor(Date.parse('2026-12-26T10:00:00Z') / 1000)
  const bad = {
    'other aud': { aud: ['0'.repeat(64)] },
    'no aud': { aud: undefined },
    'other team': { iss: 'https://someone-else.cloudflareaccess.com' },
    'no iss': { iss: undefined },
    expired: { exp: s - 1 },
    'expires now': { exp: s },
    'no exp': { exp: undefined },
    'exp as text': { exp: String(s + 3600) },
    'nbf in an hour': { nbf: s + 3600 },
    'iat in an hour': { iat: s + 3600 },
  }
  for (const [why, over] of Object.entries(bad)) assert.equal(await check(await team.token(over)), null, why)
  assert.ok(await check(await team.token({ nbf: s + 30, iat: s + 30 })), 'a clock half a minute ahead is fine')
})

test('refused: a changed token, another key, no signature, another algorithm', async () => {
  const { team, check } = await setUp()
  const good = await team.token()
  const [h, p, sig] = good.split('.')
  const forged = b64url(enc(JSON.stringify({ ...team.claims(), email: 'someone@example.org' })))
  assert.equal(await check(`${h}.${forged}.${sig}`), null, 'a changed payload')
  const other = await crypto.subtle.generateKey({ name: 'RSASSA-PKCS1-v1_5', hash: 'SHA-256', modulusLength: 2048, publicExponent: new Uint8Array([1, 0, 1]) }, true, ['sign'])
  assert.equal(await check(await team.token({}, { key: other.privateKey })), null, 'signed by a key not the team’s')
  assert.equal(await check(`${h}.${p}.`), null, 'no signature')
  assert.equal(await check(`${b64url(enc(JSON.stringify({ alg: 'none', kid: 'key-1' })))}.${p}.`), null, 'alg none')
  // alg HS256 with the team's public key as the HMAC secret: an old trick against JWT checks
  const { n } = (await team.certs()).keys[0]
  const hs = b64url(enc(JSON.stringify({ alg: 'HS256', kid: 'key-1' })))
  const mac = await crypto.subtle.importKey('raw', enc(n), { name: 'HMAC', hash: 'SHA-256' }, false, ['sign'])
  assert.equal(await check(`${hs}.${p}.${b64url(await crypto.subtle.sign('HMAC', mac, enc(`${hs}.${p}`)))}`), null, 'alg HS256')
  assert.equal(await check(await team.token({}, { alg: 'RS512' })), null)
  for (const junk of ['', 'a.b', 'a.b.c.d', `${h}.${p}.${sig}=`, `${h}.${p}.${sig}+`, 'x'.repeat(9000), `${b64url(enc('not json'))}.${p}.${sig}`, null, undefined, 42]) {
    assert.equal(await check(junk), null, String(junk).slice(0, 20))
  }
})

test('a new key id: the keys are asked for again, but at most every 5 minutes', async () => {
  const { clock, team, check } = await setUp()
  assert.ok(await check(await team.token()))
  assert.equal(team.asked, 1)
  // A token with a kid nobody knows: asked once more, then not again for 5 minutes
  assert.equal(await check(await team.token({}, { kid: 'made-up' })), null)
  assert.equal(team.asked, 1, 'not yet: the keys were fetched less than 5 minutes ago')
  clock.now += 5 * MINUTE
  assert.equal(await check(await team.token({}, { kid: 'made-up' })), null)
  assert.equal(team.asked, 2)
  for (let i = 0; i < 20; i++) await check(await team.token({}, { kid: 'made-up' }))
  assert.equal(team.asked, 2, 'a flood of strange tokens makes no flood of fetches')
  // Cloudflare turns to a new key: picked up when a token with it comes
  await team.addKey('key-2')
  clock.now += 5 * MINUTE
  assert.ok(await check(await team.token({ exp: clock.now / 1000 + 600 }, { kid: 'key-2' })))
  assert.equal(team.asked, 3)
})

test('after an hour the keys are fetched again; if that fails, the old ones last a day, then nothing', async () => {
  const { clock, team, check } = await setUp()
  const fresh = () => team.token({ iat: Math.floor(clock.now / 1000), nbf: Math.floor(clock.now / 1000), exp: Math.floor(clock.now / 1000) + 600 })
  assert.ok(await check(await fresh()))
  clock.now += HOUR
  assert.ok(await check(await fresh()))
  assert.equal(team.asked, 2)
  for (const broken of ['throw', 'status', 'redirect', 'empty']) {
    team.broken = broken
    clock.now += HOUR
    assert.ok(await check(await fresh()), `keys kept when the fetch fails (${broken})`)
  }
  clock.now += 21 * HOUR
  assert.equal(await check(await fresh()), null, 'a day without fresh keys: nothing is let in')
  team.broken = null
  clock.now += 5 * MINUTE
  assert.ok(await check(await fresh()), 'and in again once they can be fetched')
})

test('no keys to be had: nothing is let in, and nothing throws', async () => {
  for (const broken of ['throw', 'status', 'redirect', 'empty']) {
    const { team, check } = await setUp()
    team.broken = broken
    assert.equal(await check(await team.token()), null, broken)
  }
})

test('many at once share one fetch', async () => {
  const { team, check } = await setUp()
  const tokens = await Promise.all(Array.from({ length: 10 }, () => team.token()))
  const results = await Promise.all(tokens.map(t => check(t)))
  assert.ok(results.every(Boolean))
  assert.equal(team.asked, 1)
})

test('without a team name or an AUD tag, nothing is let in and nothing is fetched', async () => {
  const team = await makeTeam()
  const token = await team.token()
  for (const [t, aud] of [['', team.aud], [team.team, ''], [undefined, undefined], ['evil.example/x', team.aud], ['a..b', team.aud]]) {
    assert.equal(await makeAccessCheck({ team: t, aud, fetch: team.fetch })(token), null)
  }
  assert.equal(team.asked, 0)
  assert.ok(TEAM_RE.test('zirah-reports') && !TEAM_RE.test('-x') && !TEAM_RE.test('x.y'))
})

test('readers: only emails on the list, any case; an empty list lets nobody in', () => {
  assert.equal(isReader('reader@example.org', 'reader@example.org'), true)
  assert.equal(isReader(' Reader@Example.org , other@example.org', 'READER@example.org'), true)
  assert.equal(isReader('a@example.org other@example.org', 'other@example.org'), true)
  assert.equal(isReader('reader@example.org', 'reader@example.org.evil.example'), false)
  assert.equal(isReader('reader@example.org', 'eader@example.org'), false)
  assert.equal(isReader('', 'reader@example.org'), false)
  assert.equal(isReader(undefined, 'reader@example.org'), false)
  assert.equal(isReader('reader@example.org', undefined), false)
  assert.equal(isReader(' , ', ''), false)
})
