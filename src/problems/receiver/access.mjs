// SPDX-License-Identifier: GPL-3.0-or-later
// On Cloudflare the reading page sits behind Cloudflare Access, which signs the reader in.
// Access then sends each request on with a signed token, the Cf-Access-Jwt-Assertion
// header. The Worker doesn't take Access's word for it: it checks that token itself, here,
// with Web Crypto, before it shows anything:
//
//   - signed with RS256 by one of the team's keys, from
//     https://TEAM.cloudflareaccess.com/cdn-cgi/access/certs (kept for an hour);
//   - issued by that team (iss), for this application (aud = its AUD tag);
//   - not expired, and not from the future;
//   - for an email on the Worker's own list of readers (the READERS secret), so that a
//     mistake in the Access policy doesn't open the reports to anyone else.

import { fromB64url, isObject } from './rules.mjs'

const KEYS_FOR = 60 * 60 * 1000          // the team's keys are fetched again after an hour
const ASK_AT_MOST = 5 * 60 * 1000        // and never more often than every 5 minutes (unknown key ids)
const TRUST_KEYS_FOR = 24 * 60 * 60 * 1000 // keys that couldn't be fetched again for a day are dropped
const MAX_TOKEN = 8192
const SKEW = 60                          // seconds a token's nbf/iat may be ahead of this clock

export const TEAM_RE = /^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$/i
const PART_RE = /^[A-Za-z0-9_-]+$/
const enc = new TextEncoder()
const textOf = bytes => new TextDecoder('utf-8', { fatal: true }).decode(bytes)

// Returns check(token) → the token's claims when it is good, otherwise null. It never
// throws: anything unexpected (no team set, the keys can't be fetched, a broken token) is a no.
export function makeAccessCheck({ team, aud, fetch = (...a) => globalThis.fetch(...a), now = () => Date.now() } = {}) {
  if (typeof team !== 'string' || !TEAM_RE.test(team) || typeof aud !== 'string' || !aud) return async () => null
  const issuer = `https://${team}.cloudflareaccess.com`
  const certsUrl = `${issuer}/cdn-cgi/access/certs`
  let keys = new Map(), gotAt = -Infinity, askedAt = -Infinity, loading = null

  async function load() {
    askedAt = now()
    const res = await fetch(certsUrl, { headers: { accept: 'application/json' }, redirect: 'manual' })
    if (res.status !== 200) throw new Error(`certs answered ${res.status}`) // a redirect is a no too
    const list = (await res.json())?.keys
    const fresh = new Map()
    for (const jwk of Array.isArray(list) ? list : []) {
      if (!isObject(jwk) || jwk.kty !== 'RSA' || typeof jwk.kid !== 'string' || typeof jwk.n !== 'string' || typeof jwk.e !== 'string') continue
      if ((jwk.alg !== undefined && jwk.alg !== 'RS256') || (jwk.use !== undefined && jwk.use !== 'sig')) continue
      try {
        fresh.set(jwk.kid, await crypto.subtle.importKey('jwk', { kty: 'RSA', n: jwk.n, e: jwk.e, alg: 'RS256', ext: true },
          { name: 'RSASSA-PKCS1-v1_5', hash: 'SHA-256' }, false, ['verify']))
      } catch { /* not a key we can use */ }
    }
    if (!fresh.size) throw new Error('no usable keys')
    keys = fresh
    gotAt = now()
  }

  async function keyFor(kid) {
    const due = now() - gotAt >= KEYS_FOR || !keys.has(kid)
    if (due && !loading && now() - askedAt >= ASK_AT_MOST) loading = load().finally(() => { loading = null })
    // (one fetch at a time, and whoever comes meanwhile waits for it too)
    if (loading) try { await loading } catch { /* keep what we had, if anything */ }
    if (now() - gotAt >= TRUST_KEYS_FOR) keys = new Map()
    return keys.get(kid)
  }

  return async function check(token) {
    try {
      if (typeof token !== 'string' || token.length > MAX_TOKEN) return null
      const parts = token.split('.')
      if (parts.length !== 3 || !parts.every(p => PART_RE.test(p))) return null
      const head = JSON.parse(textOf(fromB64url(parts[0])))
      if (!isObject(head) || head.alg !== 'RS256' || typeof head.kid !== 'string') return null
      const claims = JSON.parse(textOf(fromB64url(parts[1])))
      if (!isObject(claims) || claims.iss !== issuer) return null
      const auds = Array.isArray(claims.aud) ? claims.aud : [claims.aud]
      if (!auds.includes(aud)) return null
      const t = now() / 1000
      if (typeof claims.exp !== 'number' || !(claims.exp > t)) return null
      for (const at of ['nbf', 'iat']) if (claims[at] !== undefined && !(typeof claims[at] === 'number' && claims[at] <= t + SKEW)) return null
      const key = await keyFor(head.kid)
      if (!key) return null
      const good = await crypto.subtle.verify('RSASSA-PKCS1-v1_5', key, fromB64url(parts[2]), enc.encode(`${parts[0]}.${parts[1]}`))
      return good ? claims : null
    } catch {
      return null
    }
  }
}

// Is this email on the list of readers? READERS: emails with commas or spaces between them.
// An empty list lets nobody in.
export function isReader(readers, email) {
  const list = String(readers ?? '').toLowerCase().split(/[\s,;]+/).filter(Boolean)
  return typeof email === 'string' && email !== '' && list.includes(email.toLowerCase())
}
