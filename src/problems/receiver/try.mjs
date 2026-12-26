#!/usr/bin/env node
// SPDX-License-Identifier: GPL-3.0-or-later
// Tries a report receiver the way a Zirah computer uses it, from any computer with Node:
//
//   node try.mjs [ADDRESS]      ADDRESS: https://reports.zirah.org (the default),
//                               or http://127.0.0.1:8080 for receiver.mjs on this computer
//
// It sends a test report, asks its state, deletes it with its key and asks again. Then it
// opens the reading page without signing in: Cloudflare Access must ask for a sign-in, and
// nothing may open. The test report is deleted even when a step in between goes wrong.

import { pathToFileURL } from 'node:url'

const NUMBER = /^R-[0-9A-HJKMNP-TV-Z]{5}$/
const TEST_REPORT = {
  format: 1, kind: 'problem', sentBy: 'person',
  app: { id: 'org.zirah.Problems', name: 'Problem reports', version: '' },
  problemKind: 'idea', zirah: '0.9.10', arch: 'arm64',
  text: 'A test from try.mjs, sent by the receiver’s keeper. It deletes itself at once.',
}

// Resolves to true when sending, asking and deleting work and the reading page didn't open.
export async function tryReceiver(base, { fetch = globalThis.fetch, say = console.log } = {}) {
  base = String(base).replace(/\/+$/, '')
  let good = true
  const step = (ok, words) => {
    say(`${ok === true ? 'ok  ' : ok === false ? 'FAIL' : 'note'}  ${words}`)
    if (ok === false) good = false
  }
  const call = async (method, path, body, headers = {}) => {
    const res = await fetch(base + path, {
      method, redirect: 'manual', // as Zirah computers do: they never follow one
      headers: { 'User-Agent': 'Zirah-Problems/try', Accept: 'application/json', ...(body !== undefined && { 'Content-Type': 'application/json' }), ...headers },
      body: body === undefined ? undefined : JSON.stringify(body),
    })
    const text = await res.text()
    let json = null
    try { json = JSON.parse(text) } catch { /* not JSON */ }
    return { status: res.status, json, location: res.headers.get('location') ?? '' }
  }
  const moved = a => a.status >= 300 && a.status < 400
  const toAccess = a => moved(a) && /^https:\/\/[a-z0-9-]+\.cloudflareaccess\.com\//i.test(a.location)

  // 1. Send
  let sent
  try { sent = await call('POST', '/v1/reports', TEST_REPORT) } catch (err) {
    step(false, `couldn't reach ${base} (${err.cause?.code ?? err.message})`)
    return false
  }
  if (moved(sent)) {
    step(false, `sending was sent on (${sent.status}) to ${sent.location || 'somewhere else'}. ` +
      (toAccess(sent) ? 'Cloudflare Access is in front of /v1/: the Access application must cover /read only.' : 'Zirah computers don’t follow that.'))
    return false
  }
  if (sent.status !== 201 || !NUMBER.test(sent.json?.number ?? '') || typeof sent.json?.key !== 'string') {
    step(false, `sending answered ${sent.status} ${JSON.stringify(sent.json)}`)
    return false
  }
  const { number, key } = sent.json
  step(true, `sent a test report, number ${number}`)

  // 2. Ask, 3. delete (whatever the answer was), 4. ask again
  try {
    const asked = await call('POST', '/v1/status', { numbers: [number] })
    const st = asked.json?.statuses?.[number]
    step(asked.status === 200 && st?.state === 'sent', `asked its state: ${asked.status} ${JSON.stringify(st ?? asked.json)}`)
  } finally {
    const del = await call('DELETE', `/v1/reports/${number}`, undefined, { Authorization: `Key ${key}` })
    step(del.status === 204, `deleted it with its key: ${del.status}`)
  }
  const again = await call('POST', '/v1/status', { numbers: [number] })
  step(again.status === 200 && again.json?.statuses?.[number]?.state === 'gone', `asked again: ${JSON.stringify(again.json?.statuses?.[number] ?? again.json)}`)

  // 5. The reading page, without signing in
  for (const path of ['/read/', '/read/group/0123456789abcdef']) {
    const a = await call('GET', path)
    if (toAccess(a)) step(true, `${path} asks for a Cloudflare Access sign-in`)
    else if (a.status === 200) step(false, `${path} opened without a sign-in! Take the Worker off its address at once (README.md, “Stop it”), then check Access.`)
    else if (a.status === 403) step(null, `${path} is refused by the receiver itself, but Cloudflare Access doesn't ask for a sign-in: set up the Access application for ${new URL(base).host}/read (README.md)`)
    else if (a.status === 404) step(null, `${path}: no reading page there (receiver.mjs keeps its own at /, behind its password and code)`)
    else step(null, `${path} answered ${a.status}${a.location ? ` (to ${a.location})` : ''}`)
  }
  return good
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) {
  const base = process.argv[2] ?? 'https://reports.zirah.org'
  tryReceiver(base).then(good => {
    console.log(good ? '\nThe receiver works.' : '\nSomething is wrong: see FAIL above.')
    process.exit(good ? 0 : 1)
  }, err => { console.error(`try.mjs: ${err.message}`); process.exit(1) })
}
