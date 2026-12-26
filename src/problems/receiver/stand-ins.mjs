// SPDX-License-Identifier: GPL-3.0-or-later
// Stand-ins for Cloudflare's parts, for the tests (worker.test.mjs, try.test.mjs): plain Node,
// nothing to download. What they can't show is Cloudflare itself (README.md, "On Cloudflare").
//
//   - "cloudflare:workers": its DurableObject base class;
//   - a Durable Object's storage: ctx.storage.sql on Node's own SQLite (node:sqlite), refusing
//     what Cloudflare's refuses (several statements at once, BEGIN/COMMIT, PRAGMA, undefined),
//     transactionSync, and the alarm;
//   - the namespace (idFromName, jurisdiction, get) with calls passed as RPC passes them
//     (copied both ways, nothing shared), and an object that can be put to sleep;
//   - the rate limiter;
//   - an Access team: a key pair made here, its certs, and tokens signed with it.

import { registerHooks } from 'node:module'
import { DatabaseSync } from 'node:sqlite'
import { b64url } from './rules.mjs'

registerHooks({
  resolve: (what, context, next) => what === 'cloudflare:workers' ? { url: 'stand-in:workers', shortCircuit: true } : next(what, context),
  load: (url, context, next) => url === 'stand-in:workers'
    ? { format: 'module', shortCircuit: true, source: 'export class DurableObject { constructor(ctx, env) { this.ctx = ctx; this.env = env } }' }
    : next(url, context),
})

export const loadWorker = () => import('./worker.js')

// ---------- A Durable Object's storage ----------

const REFUSED = /^\s*(BEGIN|COMMIT|END|ROLLBACK|SAVEPOINT|RELEASE|PRAGMA|ATTACH|DETACH|VACUUM)\b/i

export function makeStorage() {
  const db = new DatabaseSync(':memory:')
  const log = []        // every statement run: { query, bindings }
  let alarm = null
  const sql = {
    exec(query, ...bindings) {
      if (typeof query !== 'string') throw new TypeError('query must be a string')
      if (query.trim().replace(/;$/, '').includes(';')) throw new Error('one statement at a time, please (in these tests)')
      if (REFUSED.test(query)) throw new Error(`not allowed in a Durable Object: ${query.trim().split(/\s/)[0]}`)
      for (const b of bindings) {
        if (!(b === null || typeof b === 'string' || (typeof b === 'number' && Number.isFinite(b)) || b instanceof ArrayBuffer || ArrayBuffer.isView(b))) {
          throw new TypeError(`Cloudflare's SQL takes no ${b === undefined ? 'undefined' : typeof b} as a value`)
        }
      }
      const marks = (query.match(/\?/g) ?? []).length
      if (marks !== bindings.length) throw new Error(`${marks} places but ${bindings.length} values`)
      log.push({ query, bindings })
      const rows = db.prepare(query).all(...bindings).map(r => ({ ...r }))
      return {
        toArray: () => rows,
        one() {
          if (rows.length !== 1) throw new Error(`Expected exactly one result from SQL query, but got ${rows.length}.`)
          return rows[0]
        },
        raw: () => rows.map(r => Object.values(r))[Symbol.iterator](),
        [Symbol.iterator]: () => rows[Symbol.iterator](),
      }
    },
  }
  return {
    db, log,
    sql,
    transactionSync(fn) {
      db.exec('BEGIN')
      try { const out = fn(); db.exec('COMMIT'); return out } catch (err) { db.exec('ROLLBACK'); throw err }
    },
    async getAlarm() { return alarm },
    async setAlarm(at) { alarm = at instanceof Date ? at.getTime() : at },
    async deleteAlarm() { alarm = null },
    get alarm() { return alarm },
    // Everything that is kept, as text: to look for what must never be there.
    dump() {
      const out = []
      for (const { name } of db.prepare("SELECT name FROM sqlite_master WHERE type = 'table'").all()) {
        for (const row of db.prepare(`SELECT * FROM "${name}"`).all()) out.push(JSON.stringify({ table: name, ...row }))
      }
      return out.join('\n')
    },
  }
}

// ---------- The namespace and its objects ----------

// One object per name (and jurisdiction), each with its storage. `nap()` puts it to sleep:
// its memory is gone, its storage stays, as when Cloudflare lets an idle object go.
export function makeNamespace(Klass, env) {
  const objects = new Map()
  const space = jurisdiction => ({
    idFromName: name => ({ name, jurisdiction, toString: () => `${jurisdiction ?? ''}:${name}` }),
    get(id) {
      const key = String(id)
      if (!objects.has(key)) {
        const o = { id, storage: makeStorage(), ready: null }
        o.wake = () => {
          o.ctx = { storage: o.storage, blockConcurrencyWhile: fn => (o.ready = fn()) }
          o.it = new Klass(o.ctx, env)
        }
        o.nap = () => o.wake()
        o.ring = async () => { await o.ready; await o.it.alarm() } // the alarm goes off
        o.wake()
        objects.set(key, o)
      }
      const o = objects.get(key)
      // RPC: arguments and answers are copied, as Cloudflare does between Worker and object.
      return new Proxy({}, {
        get: (_, method) => method === 'then' ? undefined : async (...args) => {
          await o.ready
          if (typeof o.it[method] !== 'function') throw new TypeError(`no method ${String(method)}`)
          return structuredClone(await o.it[method](...structuredClone(args)))
        },
      })
    },
  })
  const top = space(undefined)
  top.jurisdiction = j => space(j)
  top.objects = objects
  top.only = () => { if (objects.size !== 1) throw new Error(`${objects.size} objects`); return [...objects.values()][0] }
  return top
}

// Cloudflare's rate limiter: `most` per key (until reset), and the keys it was given.
export function makeLimiter(most = Infinity) {
  const counts = new Map(), keys = []
  return {
    keys, most,
    async limit({ key }) {
      keys.push(key)
      const n = (counts.get(key) ?? 0) + 1
      counts.set(key, n)
      return { success: n <= this.most }
    },
    reset() { counts.clear() },
  }
}

// ---------- An Access team ----------

const enc = s => new TextEncoder().encode(s)
const RSA = { name: 'RSASSA-PKCS1-v1_5', hash: 'SHA-256' }
const newPair = () => crypto.subtle.generateKey({ ...RSA, modulusLength: 2048, publicExponent: new Uint8Array([1, 0, 1]) }, true, ['sign', 'verify'])

export async function makeTeam({ team = 'zirah-test', aud = 'f0'.repeat(32), now = () => Date.now() } = {}) {
  const pairs = new Map([['key-1', await newPair()]])
  const issuer = `https://${team}.cloudflareaccess.com`
  const certsUrl = `${issuer}/cdn-cgi/access/certs`
  const t = { team, aud, issuer, certsUrl, pairs, asked: 0, broken: null }
  // The answer of …/cdn-cgi/access/certs: the public keys, as Cloudflare gives them.
  t.certs = async () => {
    const keys = []
    for (const [kid, pair] of pairs) {
      const { kty, n, e } = await crypto.subtle.exportKey('jwk', pair.publicKey)
      keys.push({ kid, kty, alg: 'RS256', use: 'sig', e, n })
    }
    return { keys, public_cert: { kid: keys[0]?.kid, cert: '(left out here)' }, public_certs: [] }
  }
  t.addKey = async kid => { pairs.set(kid, await newPair()) }
  // A fetch that knows only the certs address: anything else is a test going online.
  t.fetch = async (url, init = {}) => {
    if (String(url) !== certsUrl) throw new Error(`no network in tests: ${url}`)
    t.asked++
    if (t.broken === 'throw') throw new TypeError('fetch failed')
    if (t.broken === 'status') return new Response('no', { status: 500 })
    if (t.broken === 'redirect') return new Response(null, { status: 302, headers: { Location: 'https://elsewhere.example/' } })
    if (t.broken === 'empty') return Response.json({ keys: [] })
    if (init.redirect !== 'manual') throw new Error('the certs must be asked for without following redirects')
    return Response.json(await t.certs())
  }
  t.claims = (over = {}) => {
    const s = Math.floor(now() / 1000)
    return {
      aud: [aud], email: 'reader@example.org', exp: s + 3600, iat: s, nbf: s, iss: issuer, type: 'app',
      identity_nonce: 'nonce', sub: '7335d417-61da-459d-899c-0a01c76a2f94', country: 'XX', ...over,
    }
  }
  // A token, signed with the team's key (or as told otherwise).
  t.token = async (over = {}, { kid = 'key-1', alg = 'RS256', key } = {}) => {
    const head = b64url(enc(JSON.stringify({ alg, kid, typ: 'JWT' })))
    const body = b64url(enc(JSON.stringify(t.claims(over))))
    const sig = await crypto.subtle.sign(RSA, key ?? pairs.get(kid)?.privateKey ?? pairs.get('key-1').privateKey, enc(`${head}.${body}`))
    return `${head}.${body}.${b64url(sig)}`
  }
  return t
}
