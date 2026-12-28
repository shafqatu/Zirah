// SPDX-License-Identifier: GPL-3.0-or-later
// The reading page's HTML, for both coats. Every value put into a page is escaped unless it
// is itself an html`` piece, so nothing a report holds can become markup.
//
// Options every page takes:
//   base        where the reading page lives: "" (the Node coat, at /) or "/read" (Cloudflare)
//   csrf        the form token for the reader
//   signOutUrl  a link to sign out with (Cloudflare Access); without it, the Node coat's form

import { LIMITS, STATES, CHECK_PARTS } from './rules.mjs'

export const SECURITY_HEADERS = Object.freeze({
  'Content-Security-Policy': "default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'",
  'X-Content-Type-Options': 'nosniff',
  'Referrer-Policy': 'no-referrer',
  'Cache-Control': 'no-store',
})

// ---------- HTML with escaping by default ----------

class Html { constructor(s) { this.s = s } toString() { return this.s } }
export const raw = s => new Html(s)
const ESCAPES = { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }
const show = v => v instanceof Html ? v.s : Array.isArray(v) ? v.map(show).join('')
  : v == null || v === false ? '' : String(v).replace(/[&<>"']/g, c => ESCAPES[c])
export const html = (strings, ...values) => raw(strings.reduce((out, s, i) => out + show(values[i - 1]) + s))

const CSS = `
:root{--ink:#1d2733;--soft:#5d6c7c;--line:#dde3ea;--steel:#36597d;--bg:#f3f5f8}
*{box-sizing:border-box}
body{margin:0;font:15px/1.5 system-ui,-apple-system,"Segoe UI",sans-serif;color:var(--ink);background:var(--bg)}
header{display:flex;justify-content:space-between;align-items:center;padding:10px 24px;background:#fff;border-bottom:1px solid var(--line)}
header a{font-weight:650;color:var(--ink);text-decoration:none}
header form{margin:0}
main{max-width:1100px;margin:24px auto;padding:0 24px}
h1{font-size:22px;margin:0 0 6px}
a{color:var(--steel)}
.card{background:#fff;border:1px solid var(--line);border-radius:10px;padding:16px 20px;margin:0 0 16px}
table{width:100%;border-collapse:collapse;background:#fff;border:1px solid var(--line);border-radius:10px;overflow:hidden;margin-bottom:16px}
th,td{padding:8px 12px;text-align:left;border-bottom:1px solid var(--line);vertical-align:top}
th{font-size:13px;font-weight:600;color:var(--soft);background:#f8fafc}
.fields th{width:160px}
.fields ol{margin:0;padding-left:22px}
pre{white-space:pre-wrap;overflow-wrap:anywhere;background:#141c26;color:#e7edf3;padding:16px;border-radius:10px;font:13px/1.5 ui-monospace,Menlo,Consolas,monospace}
code{font:13px ui-monospace,Menlo,Consolas,monospace}
.muted{color:var(--soft);font-size:13px}
.error{color:#a3352f;font-weight:600}
.badge{display:inline-block;margin:0 4px 2px 0;padding:0 8px;border-radius:999px;font-size:12px;font-weight:600;white-space:nowrap}
.sent{background:#fbe8c4;color:#77480a}.read{background:#dce6f2;color:#24466a}.fixed{background:#d5efdb;color:#1c5c2b}
.actions{display:flex;flex-wrap:wrap;gap:8px 20px;align-items:center}
.actions form,.filters{display:flex;gap:6px;align-items:center;margin:0}
.filters{margin-bottom:16px}
input,select,button{font:inherit;padding:6px 10px;border:1px solid var(--line);border-radius:6px;background:#fff;color:var(--ink)}
button{background:var(--steel);border-color:var(--steel);color:#fff;cursor:pointer}
button.plain{background:#fff;color:var(--ink);border-color:var(--line)}
button.danger{background:#a3352f;border-color:#a3352f}
a.button{display:inline-block;font:inherit;padding:6px 10px;border:1px solid var(--line);border-radius:6px;background:#fff;color:var(--ink);text-decoration:none}
.downloads{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin:0 0 10px}
td.pick,th.pick{width:34px;padding-right:0}
.signin{max-width:380px;margin:10vh auto}
.signin label{display:block;margin:12px 0}
.signin input{display:block;width:100%;margin-top:4px}
.dots{display:flex;gap:3px;flex-wrap:wrap;max-width:140px}
.dot{display:inline-block;width:10px;height:10px;border-radius:50%;background:#c4ccd6}
.v-works{background:#16a34a}.v-step{background:#d97706}.v-notyet{background:#dc2626}.v-nothere{background:#94a3b8}.v-untried{background:#fff;box-shadow:inset 0 0 0 1.5px #94a3b8}
.badge.v-works{background:#d5efdb;color:#1c5c2b}.badge.v-step{background:#fbe8c4;color:#77480a}.badge.v-notyet{background:#f8d7d5;color:#8a2a25}
.badge.v-nothere,.badge.v-untried{background:#e7ebf0;color:#3e4a57;box-shadow:none}
.waiting{background:#fbe8c4;color:#77480a}.shown{background:#d5efdb;color:#1c5c2b}.left-out{background:#e7ebf0;color:#3e4a57}
.parts{display:flex;flex-wrap:wrap;gap:2px}
`

export const csrfField = csrf => html`<input type="hidden" name="csrf" value="${csrf}">`

function signOut({ csrf, signOutUrl }) {
  if (signOutUrl) return html`<a href="${signOutUrl}">Sign out</a>`
  return csrf ? html`<form method="post" action="/sign-out">${csrfField(csrf)}<button class="plain">Sign out</button></form>` : ''
}

export function layout(title, body, opts = {}) {
  return html`<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="robots" content="noindex, nofollow"><title>${title} · Zirah reports</title><style>${raw(CSS)}</style></head>
<body><header><a href="${opts.base ?? ''}/">Zirah reports</a>${signOut(opts)}</header>
<main>${body}</main></body></html>`
}

// A page that says what went wrong, with the way back.
export const problemPage = (message, opts = {}) =>
  layout('Problem', html`<div class="card"><p>${message}</p><p><a href="${opts.base ?? ''}/">Back</a></p></div>`, { base: opts.base })

export const PROBLEM_LABELS = { 'doesnt-work': 'Doesn’t work', 'looks-wrong': 'Looks wrong', 'too-slow': 'Too slow', 'closed-or-froze': 'Closed or froze', idea: 'Idea' }
export const PART_LABELS = {
  wifi: 'Wi-Fi', bluetooth: 'Bluetooth', speakers: 'Speakers', mic: 'Microphone', camera: 'Camera', graphics: 'Graphics',
  touchpad: 'Touchpad', keys: 'Keys', sleep: 'Sleep', battery: 'Battery', fingerprint: 'Fingerprint', disk: 'Disk',
  secureboot: 'Secure Boot', printers: 'Printers',
}
export const VERDICT_LABELS = { works: 'works', step: 'after a step', notyet: 'not yet', nothere: 'not here', untried: 'not tried' }
// A checked computer's name: its maker and model, or that it gave none
const computerName = c => [c?.maker, c?.model].filter(Boolean).join(' ') || 'a computer without a name'
const whatOf = r => r.kind === 'crash' ? (r.signal ?? 'Crash')
  : r.kind === 'check' ? `This computer: ${computerName(r.check?.computer)}` : PROBLEM_LABELS[r.problemKind]
// The 14 parts as small dots, in the list's order (a part not given counts as not tried)
const partDots = parts => html`<span class="dots">${CHECK_PARTS.map(k => {
  const v = parts?.[k] ?? 'untried'
  return html`<span class="dot v-${v}" title="${PART_LABELS[k]}: ${VERDICT_LABELS[v]}"></span>`
})}</span>`
// The same, in words: only the parts the check gave
const partWords = parts => html`<span class="parts">${CHECK_PARTS.filter(k => parts?.[k]).map(k =>
  html`<span class="badge v-${parts[k]}">${PART_LABELS[k]}: ${VERDICT_LABELS[parts[k]]}</span>`)}</span>`
const when = iso => String(iso).replace('T', ' ').replace('Z', ' UTC')
const badge = (state, fixedIn) => html`<span class="badge ${state}">${state === 'fixed' && fixedIn ? `fixed in ${fixedIn}` : state}</span>`
const stateCounts = counts => STATES.filter(s => counts[s]).map(s => html`<span class="badge ${s}">${counts[s]} ${s}</span>`)

// ---------- The Node coat's sign-in ----------

export function signInPage(csrf, step, message = '') {
  const code = step === 'code'
  return layout('Sign in', html`<div class="card signin"><h1>Zirah reports</h1>
<p class="muted">Step ${code ? 2 : 1} of 2</p>${message ? html`<p class="error">${message}</p>` : ''}
<form method="post" action="${code ? '/sign-in/code' : '/sign-in'}">${csrfField(csrf)}
${code
    ? html`<label>6-digit code from your authenticator app<input name="code" inputmode="numeric" autocomplete="one-time-code" maxlength="6" required autofocus></label>`
    : html`<label>Password<input type="password" name="password" autocomplete="current-password" required autofocus></label>`}
<button>${code ? 'Sign in' : 'Next'}</button></form></div>`)
}
export const tooManyTries = minutes => `Too many wrong tries. Wait ${minutes} minute${minutes === 1 ? '' : 's'}, then try again.`

// ---------- The reading page ----------

// How many rows for the list of computers wait, are shown and were left out; a link to them.
function computersLine(counts, base) {
  if (!counts || !(counts.waiting || counts.shown || counts['left-out'])) return ''
  return html`<p class="card"><a href="${base}/computers"><b>Computers for the list</b></a>: ${counts.waiting} waiting to be looked at · ${counts.shown} on the list · ${counts['left-out']} left out</p>`
}

// view: what groupsView() gives (apps, shown, hidden), plus the totals, the filters and the
// rows for the list of computers (computers: {waiting, shown, 'left-out'}).
export function groupsPage({ apps, shown, hidden = 0, totalReports, totalGroups, app = '', state = '', computers }, opts = {}) {
  const base = opts.base ?? ''
  const option = (value, label, current) => html`<option value="${value}"${value === current ? raw(' selected') : ''}>${label}</option>`
  const rows = shown.map(g => html`<tr>
<td class="pick"><input type="checkbox" name="g" value="${g.id}" aria-label="Pick ${g.sample.app.name}"></td>
<td><a href="${base}/group/${g.id}">${g.sample.app.name}</a><div class="muted">${g.sample.app.id}</div></td>
<td>${whatOf(g.sample)}</td><td>${g.count}</td><td>${when(g.newest)}</td><td>${stateCounts(g.counts)}</td></tr>`)
  return layout('Reports', html`<h1>Reports</h1>
<p class="muted">${totalReports} reports in ${totalGroups} groups. Each report is deleted ${LIMITS.keepDays} days after it arrived.</p>
${computersLine(computers, base)}
<form class="filters" method="get" action="${base}/">
<select name="app" aria-label="App">${option('', 'All apps', app)}${apps.map(([id, name]) => option(id, `${name} (${id})`, app))}</select>
<select name="state" aria-label="State">${option('', 'Any state', state)}${STATES.map(s => option(s, s, state))}</select>
<button class="plain">Show</button></form>
${shown.length
    ? html`<form method="get" action="${base}/download">
<div class="downloads"><button class="plain">Download selected</button><a class="button" href="${base}/download?all=1">Download all</a>
<span class="muted">as one file, newest first</span></div>
<table><tr><th class="pick"><span class="muted">Pick</span></th><th>App</th><th>Signal or problem</th><th>Reports</th><th>Newest</th><th>States</th></tr>${rows}</table></form>`
    : html`<p class="card">${app || state ? 'No groups match.' : 'No reports yet.'}</p>`}${hidden
    ? html`\n<p class="muted">And ${hidden} older group${hidden === 1 ? '' : 's'}: pick an app or a state to see them.</p>` : ''}`, opts)
}

// The three actions, for one report or a whole group.
function actionForms(target, csrf, what) {
  return html`<div class="card actions">
<form method="post" action="${target}">${csrfField(csrf)}<input type="hidden" name="do" value="read"><button class="plain">Mark read</button></form>
<form method="post" action="${target}">${csrfField(csrf)}<input type="hidden" name="do" value="fixed">
<label for="version">Fixed in</label><input id="version" name="version" placeholder="0.9.7" size="8" required><button>Mark fixed</button></form>
<form method="post" action="${target}">${csrfField(csrf)}<input type="hidden" name="do" value="delete">
<label><input type="checkbox" name="sure" value="yes" required> Yes, delete ${what}</label><button class="danger">Delete</button></form></div>`
}

// One group: its newest report (sample), the counts by state, and its reports newest first
// (perhaps only the newest of them: total says how many there are).
export function groupPage({ id, sample, counts, reports, total = reports.length }, opts = {}) {
  const base = opts.base ?? ''
  const frames = (sample.frames ?? []).slice(0, 3)
  const pc = sample.kind === 'check' ? sample.check?.computer : null
  return layout(sample.app.name, html`<p><a href="${base}/">← All groups</a></p>
<h1>${sample.app.name} · ${whatOf(sample)}</h1>
<p class="muted">${sample.app.id} · ${sample.kind} · ${total} report${total === 1 ? '' : 's'} ${stateCounts(counts)}</p>
${frames.length ? html`<div class="card"><div class="muted">First frames</div>${frames.map(f => html`<div><code>${f}</code></div>`)}</div>` : ''}
${pc ? html`<div class="card"><div class="muted">The newest check</div><div>${[pc.cpu, ...(pc.gpu ?? []), pc.wifi].filter(Boolean).join(' · ')}</div>${partWords(sample.check.parts)}</div>` : ''}
${actionForms(`${base}/group/${id}`, opts.csrf, 'all of them')}
<p class="downloads"><a class="button" href="${base}/download?g=${id}">Download this group</a></p>
<table><tr><th>Number</th><th>Received</th><th>App version</th><th>Zirah</th><th>Arch</th><th>Sent by</th><th>State</th></tr>
${reports.map(r => html`<tr><td><a href="${base}/report/${r.number}">${r.number}</a></td><td>${when(r.received)}</td><td>${r.app.version}</td>
<td>${r.zirah}</td><td>${r.arch}</td><td>${r.sentBy}</td><td>${badge(r.state, r.fixedIn)}</td></tr>`)}</table>${total > reports.length
    ? html`\n<p class="muted">The newest ${reports.length} of ${total}.</p>` : ''}`, opts)
}

export function reportPage(r, opts = {}) {
  const base = opts.base ?? ''
  const row = (label, value) => html`<tr><th>${label}</th><td>${value}</td></tr>`
  return layout(r.number, html`<p><a href="${base}/group/${r.group}">← This report’s group</a></p>
<h1>${r.number} ${badge(r.state, r.fixedIn)}</h1>
${actionForms(`${base}/report/${r.number}`, opts.csrf, 'this report')}
<p class="downloads"><a class="button" href="${base}/download?r=${r.number}">Download this report</a></p>
<table class="fields">
${row('Received', when(r.received))}${row('Kind', r.kind)}
${row('App', html`${r.app.name} <span class="muted">${r.app.id}</span>`)}${row('App version', r.app.version)}
${r.kind === 'crash' ? row('Signal', r.signal ?? '—') : r.kind === 'check' ? checkRows(r.check, row) : row('Problem', PROBLEM_LABELS[r.problemKind])}
${row('Sent by', r.sentBy)}
${r.consent ? row('Consent', html`since ${r.consent.since} · words: ${r.consent.words}`) : ''}
${row('Zirah', r.zirah)}${row('Arch', r.arch)}${row('Format', r.format)}
${row('State', r.state === 'fixed' ? `fixed in ${r.fixedIn}` : r.state)}
${r.frames?.length ? row('Frames', html`<ol>${r.frames.map(f => html`<li><code>${f}</code></li>`)}</ol>`) : ''}
</table>
<h2>Report text</h2><pre>${r.text}</pre>`, opts)
}

// A check's own lines on its report page: the computer, its parts, the steps, the list.
function checkRows(check, row) {
  const pc = check?.computer ?? {}
  return html`${row('This computer', html`${computerName(pc)}${pc.chassis ? html` <span class="muted">${pc.chassis}</span>` : ''}`)}
${row('Chips', [pc.cpu, pc.memory, ...(pc.gpu ?? []), pc.wifi].filter(Boolean).join(' · ') || '—')}
${row('Parts', partWords(check?.parts))}
${row('Steps', check?.steps?.length ? html`${check.steps.map(s => html`<code>${s}</code> `)}` : '—')}
${row('The list', check?.list ? 'asked to be on the public list' : 'not for the list')}`
}

// The rows for the public list of computers (Show / Leave out). view: { waiting, shown,
// 'left-out': rows newest first, each with `report` (is its report still kept?), and
// counts: how many there are of each }.
export function computersPage(view, opts = {}) {
  const base = opts.base ?? ''
  const counts = view.counts ?? {}
  const action = (r, what, label, cls = 'plain') => html`<form method="post" action="${base}/computer/${r.number}">${csrfField(opts.csrf)}<input type="hidden" name="do" value="${what}"><button class="${cls}">${label}</button></form>`
  const table = (rows, buttons) => html`<table><tr><th>Computer</th><th>Chips</th><th>Zirah</th><th>Month</th><th>Parts</th><th>Report</th><th></th></tr>
${rows.map(r => html`<tr><td><b>${computerName(r)}</b></td><td>${[r.cpu, ...(r.gpu ?? []), r.wifi].filter(Boolean).join(' · ')}</td>
<td>${r.zirah} <span class="muted">${r.arch}</span></td><td>${r.made}</td><td>${partDots(r.parts)}</td>
<td>${r.report ? html`<a href="${base}/report/${r.number}">${r.number}</a>` : html`<span class="muted">${r.number}, gone</span>`}</td>
<td><div class="actions">${buttons(r)}</div></td></tr>`)}</table>`
  const part = (state, title, words, rows, buttons) => html`<h2>${title} <span class="badge ${state}">${counts[state] ?? rows.length}</span></h2>
<p class="muted">${words}</p>${rows.length ? table(rows, buttons) : html`<p class="card">None.</p>`}${(counts[state] ?? 0) > rows.length
    ? html`<p class="muted">The newest ${rows.length} of ${counts[state]}.</p>` : ''}`
  return layout('Computers for the list', html`<p><a href="${base}/">← All groups</a></p>
<h1>Computers for the list</h1>
<p class="muted">Rows from checks sent with the second tick. Only what a row shows goes on the list at zirah.org: the maker and model, the chips, Zirah’s version, the month and the parts. A row that isn’t on the list goes when its report goes; one on the list stays until it is removed with the report’s key, or left out here.</p>
${part('waiting', 'Waiting to be looked at', 'Nothing of these is public yet.', view.waiting ?? [], r => [action(r, 'show', 'Show', ''), action(r, 'leave-out', 'Leave out')])}
${part('shown', 'On the list', 'Public at zirah.org/computers.html, newest first.', view.shown ?? [], r => action(r, 'leave-out', 'Leave out'))}
${part('left-out', 'Left out', 'Never public; each goes when its report goes.', view['left-out'] ?? [], r => action(r, 'show', 'Show'))}`, opts)
}
